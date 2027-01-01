#include "Clips.hpp"

#include "rmw/base/Limits.hpp"

#include <format>
#include <limits>
#include <utility>

namespace rmw::model
{
namespace
{

using json::Json;

Clip readClip(Glb& glb, const Json& animation, std::span<const int> nodes, std::size_t& keys, Shape& shape)
{
    Clip clip;
    const Json* channels = arrayIn(animation, "channels");
    const Json* samplers = arrayIn(animation, "samplers");
    if (channels == nullptr || samplers == nullptr)
    {
        glb.bad(Problem::Damaged, "an animation");
        return clip;
    }
    if (channels->size() > limits::kModelMaxNodes * 4)
    {
        glb.bad(Problem::TooMuch, "an animation");
        return clip;
    }
    float first = limits::kModelMaxClipSeconds;
    float last = 0.0F;
    for (const Json& one : *channels)
    {
        const Json* target = objectIn(one, "target");
        if (target == nullptr)
        {
            glb.bad(Problem::Damaged, "an animation");
            return clip;
        }
        const auto node = glb.index(*target, "node");
        const std::string path = json::stringOr(*target, "path", "");
        if (path == "weights")
        {
            if (std::ranges::find(shape.about.notes, Note::MorphsIgnored) == shape.about.notes.end())
            {
                shape.about.notes.push_back(Note::MorphsIgnored);
            }
            continue;
        }
        if (!node || (path != "translation" && path != "rotation" && path != "scale"))
        {
            continue; // (an extension's)
        }
        const auto which = glb.index(one, "sampler");
        if (*node >= nodes.size() || !which || *which >= samplers->size())
        {
            glb.bad(Problem::Damaged, "an animation");
            return clip;
        }
        const Json& sampler = (*samplers)[*which];
        const auto input = glb.index(sampler, "input");
        const auto output = glb.index(sampler, "output");
        if (!input || !output)
        {
            glb.bad(Problem::Damaged, "an animation");
            return clip;
        }
        Channel channel;
        channel.node = nodes[*node];
        channel.path = path == "translation" ? Path::At : path == "rotation" ? Path::Turn : Path::Size;
        const std::string between = json::stringOr(sampler, "interpolation", "LINEAR");
        channel.between = between == "STEP"          ? Between::Step
                          : between == "CUBICSPLINE" ? Between::Cubic
                                                     : Between::Linear;
        channel.times = glb.floats(*input, {"SCALAR"}, keys);
        if (!glb.good())
        {
            return clip;
        }
        const std::size_t parts = channel.path == Path::Turn ? 4 : 3;
        const std::size_t each = channel.between == Between::Cubic ? 3 : 1;
        channel.values = glb.floats(*output, {parts == 4 ? "VEC4" : "VEC3"}, channel.times.size() * each);
        if (!glb.good() || channel.values.size() != channel.times.size() * each * parts)
        {
            glb.bad(Problem::Damaged, "an animation");
            return clip;
        }
        keys -= channel.times.size();
        if (!std::ranges::is_sorted(channel.times) || channel.times.front() < 0.0F)
        {
            glb.bad(Problem::Damaged, "the times of an animation");
            return clip;
        }
        if (channel.times.back() > limits::kModelMaxClipSeconds)
        {
            glb.bad(Problem::TooMuch, "an animation is too long");
            return clip;
        }
        if (shape.nodes[static_cast<std::size_t>(channel.node)].fixed)
        {
            continue;
        }
        first = std::min(first, channel.times.front());
        last = std::max(last, channel.times.back());
        clip.channels.push_back(std::move(channel));
    }
    clip.length = std::max(0.0F, last - first);
    for (Channel& channel : clip.channels)
    {
        for (float& time : channel.times)
        {
            time -= first;
        }
    }
    return clip;
}

// What takes `way` back through the directions of `m`; nothing when they are flat.
std::optional<V3> undo(const Matrix& m, V3 way) noexcept
{
    const V3 a = cross(m.y, m.z);
    const V3 b = cross(m.z, m.x);
    const V3 c = cross(m.x, m.y);
    const float all = dot(m.x, a);
    const V3 back = V3{dot(a, way), dot(b, way), dot(c, way)} * (1.0F / all);
    return std::abs(all) > 1e-20F && finite(back) ? std::optional(back) : std::nullopt;
}

// A walk that goes somewhere would leave its room: it walks where it is.
void stay(const Shape& shape, Clip& clip, float tall)
{
    if (clip.length <= 0.0F)
    {
        return;
    }
    Joints joints;
    pose(shape, {.now = &clip}, joints);
    for (Channel& channel : clip.channels)
    {
        if (channel.path != Path::At || channel.times.size() < 2)
        {
            continue;
        }
        const auto& own = shape.nodes[static_cast<std::size_t>(channel.node)];
        const Matrix parent = own.parent >= 0 ? joints.nodes[static_cast<std::size_t>(own.parent)] : Matrix{};
        const std::size_t each = channel.between == Between::Cubic ? 9 : 3;
        const std::size_t middle = channel.between == Between::Cubic ? 3 : 0;
        const auto value = [&](std::size_t key) {
            const float* v = &channel.values[(key * each) + middle];
            return V3{v[0], v[1], v[2]};
        };
        const std::size_t keys = channel.times.size();
        V3 gone = parent.way(value(keys - 1) - value(0));
        gone.y = 0.0F;
        if (!(std::sqrt(dot(gone, gone)) > tall * 0.12F))
        {
            continue;
        }
        const auto back = undo(parent, gone);
        if (!back)
        {
            continue;
        }
        const float from = channel.times.front();
        const float over = std::max(channel.times.back() - from, 1e-4F);
        std::vector<float> values;
        values.reserve(keys * 3);
        for (std::size_t key = 0; key < keys; ++key)
        {
            const V3 v = value(key) - *back * ((channel.times[key] - from) / over);
            values.insert(values.end(), {v.x, v.y, v.z});
        }
        channel.values = std::move(values);
        channel.between = channel.between == Between::Cubic ? Between::Linear : channel.between;
    }
}

// The places of the vertices of a piece, in the model's own measures.
void bend(const Shape& shape, const Piece& piece, const Joints& joints, std::vector<V3>& into)
{
    into.resize(piece.vertices);
    if (piece.skin < 0)
    {
        const Matrix& m = joints.nodes[static_cast<std::size_t>(piece.node)];
        for (std::size_t i = 0; i < piece.vertices; ++i)
        {
            into[i] = m.place(shape.at[piece.firstVertex + i]);
        }
        return;
    }
    const Skin& skin = shape.skins[static_cast<std::size_t>(piece.skin)];
    std::vector<Matrix> moves(skin.joints.size());
    for (std::size_t j = 0; j < moves.size(); ++j)
    {
        moves[j] = joints.nodes[static_cast<std::size_t>(skin.joints[j])] * skin.back[j];
    }
    for (std::size_t i = 0; i < piece.vertices; ++i)
    {
        const std::size_t v = piece.firstVertex + i;
        V3 place;
        for (std::size_t k = 0; k < 4; ++k)
        {
            place = place + moves[shape.joints[v][k]].place(shape.at[v]) * shape.weights[v][k];
        }
        into[i] = place;
    }
}

} // namespace

std::string shortText(std::string text)
{
    std::erase_if(text, [](char c) { return static_cast<unsigned char>(c) < 0x20; });
    if (text.size() > limits::kShortTextMaxBytes)
    {
        std::size_t end = limits::kShortTextMaxBytes;
        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U)
        {
            --end; // not in the middle of a letter
        }
        text.resize(end);
    }
    return text;
}

void eachPlace(const Shape& shape, const Moving& moving, const std::function<void(V3)>& tell)
{
    Joints joints;
    pose(shape, moving, joints);
    std::vector<V3> places;
    for (const Piece& piece : shape.pieces)
    {
        bend(shape, piece, joints, places);
        for (const V3& p : places)
        {
            if (finite(p))
            {
                tell(p);
            }
        }
    }
}

Box boxOf(const Shape& shape, const Moving& moving)
{
    Box box;
    eachPlace(shape, moving, [&box](V3 p) {
        box.low = {std::min(box.low.x, p.x), std::min(box.low.y, p.y), std::min(box.low.z, p.z)};
        box.high = {std::max(box.high.x, p.x), std::max(box.high.y, p.y), std::max(box.high.z, p.z)};
    });
    return box;
}

void readClips(Glb& glb, const Wishes& wishes, std::span<const int> nodes, Shape& shape)
{
    shape.about.plays.fill(-1);
    const std::size_t count = glb.count("animations", limits::kModelMaxClips);
    std::array<int, kActions> sure{};
    sure.fill(std::numeric_limits<int>::max());
    for (std::size_t i = 0; i < count; ++i)
    {
        const Json* animation = glb.item("animations", i);
        if (animation == nullptr)
        {
            return;
        }
        std::string name = json::stringOr(*animation, "name", "");
        if (const auto named = actionNamed(name))
        {
            const auto action = static_cast<std::size_t>(named->action);
            if (named->sure < sure[action])
            {
                sure[action] = named->sure;
                shape.about.plays[action] = static_cast<int>(i);
            }
        }
        shape.about.clips.push_back(shortText(std::move(name)));
    }
    for (std::size_t action = 0; action < kActions; ++action)
    {
        if (wishes.clips[action].empty())
        {
            continue;
        }
        const auto wished = std::ranges::find(shape.about.clips, wishes.clips[action]);
        if (wished != shape.about.clips.end())
        {
            shape.about.plays[action] = static_cast<int>(wished - shape.about.clips.begin());
        }
    }
    const bool none = std::ranges::all_of(shape.about.plays, [](int clip) { return clip < 0; });
    if (none && count == 1)
    {
        shape.about.plays[0] = 0; // the only one it has: what it does all the time
    }
    else if (none)
    {
        shape.about.notes.push_back(count == 0 ? Note::NoClips : Note::ClipsUnknown);
    }
    std::size_t keys = limits::kModelMaxKeys;
    for (std::size_t action = 0; action < kActions; ++action)
    {
        if (shape.about.plays[action] < 0)
        {
            continue;
        }
        const Json* animation = glb.item("animations", static_cast<std::size_t>(shape.about.plays[action]));
        if (animation == nullptr)
        {
            return;
        }
        Clip clip = readClip(glb, *animation, nodes, keys, shape);
        if (!glb.good())
        {
            return;
        }
        if (clip.channels.empty())
        {
            shape.about.plays[action] = -1; // nothing in it moves
            continue;
        }
        shape.clips[action] = std::move(clip);
    }
}

void steadyClips(Shape& shape)
{
    const float tall = std::max(shape.half.y * 2.0F, std::max(shape.half.x, shape.half.z)) / shape.unit;
    for (auto& clip : shape.clips)
    {
        if (!clip)
        {
            continue;
        }
        stay(shape, *clip, tall);
        constexpr int kLooks = 12;
        float low = 1e30F;
        V3 middle;
        for (int i = 0; i < kLooks; ++i)
        {
            const float at = clip->length * static_cast<float>(i) / static_cast<float>(kLooks);
            const Box box = boxOf(shape, {.now = &*clip, .at = at});
            low = std::min(low, box.low.y);
            middle = middle + (box.low + box.high) * (0.5F / static_cast<float>(kLooks));
        }
        const V3 shift{shape.middle.x - middle.x, shape.middle.y - low, shape.middle.z - middle.z};
        clip->shift = finite(shift) ? shift : V3{};
    }
}

} // namespace rmw::model
