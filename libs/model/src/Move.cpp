#include "Shape.hpp"

// Where every part of a model is at one instant. At every frame: nothing here allocates once it has run.
namespace rmw::model
{
namespace
{

Turn unit(Turn q) noexcept
{
    const float length = std::sqrt((q.x * q.x) + (q.y * q.y) + (q.z * q.z) + (q.w * q.w));
    if (!(length > 1e-12F) || !std::isfinite(length))
    {
        return {};
    }
    const float s = 1.0F / length;
    return {q.x * s, q.y * s, q.z * s, q.w * s};
}

// The short way from one to the other. (Keys are close: the plain mean, made whole again, is as good as the
// arc.)
Turn between(const Turn& a, const Turn& b, float t) noexcept
{
    const float way = ((a.x * b.x) + (a.y * b.y) + (a.z * b.z) + (a.w * b.w)) < 0.0F ? -t : t;
    const float s = 1.0F - t;
    return unit(
        {(a.x * s) + (b.x * way), (a.y * s) + (b.y * way), (a.z * s) + (b.z * way), (a.w * s) + (b.w * way)});
}

// `parts` numbers of a channel at a time.
std::array<float, 4> valueAt(const Channel& channel, float at, std::size_t parts) noexcept
{
    const auto& times = channel.times;
    const std::size_t each = channel.between == Between::Cubic ? parts * 3 : parts;
    const std::size_t middle = channel.between == Between::Cubic ? parts : 0;
    const auto next = static_cast<std::size_t>(std::ranges::upper_bound(times, at) - times.begin());
    const std::size_t a = next == 0 ? 0 : next - 1;
    const std::size_t b = std::min(next, times.size() - 1);
    const float* va = channel.values.data() + (a * each);
    const float* vb = channel.values.data() + (b * each);
    std::array<float, 4> out{};
    const float over = times[b] - times[a];
    if (a == b || next == 0 || channel.between == Between::Step || !(over > 0.0F))
    {
        for (std::size_t i = 0; i < parts; ++i)
        {
            out[i] = va[middle + i];
        }
        return out;
    }
    const float t = (at - times[a]) / over;
    if (channel.between == Between::Cubic)
    {
        const float t2 = t * t;
        const float t3 = t2 * t;
        for (std::size_t i = 0; i < parts; ++i)
        {
            out[i] = (((2.0F * t3) - (3.0F * t2) + 1.0F) * va[parts + i]) +
                     ((t3 - (2.0F * t2) + t) * over * va[(parts * 2) + i]) +
                     (((3.0F * t2) - (2.0F * t3)) * vb[parts + i]) + ((t3 - t2) * over * vb[i]);
        }
        return out;
    }
    if (parts == 4)
    {
        const Turn q = between(Turn{va[0], va[1], va[2], va[3]}, Turn{vb[0], vb[1], vb[2], vb[3]}, t);
        return {q.x, q.y, q.z, q.w};
    }
    for (std::size_t i = 0; i < parts; ++i)
    {
        out[i] = mix(va[i], vb[i], t);
    }
    return out;
}

void stand(const Shape& shape, const Clip* clip, float at, std::vector<Stand>& into)
{
    into.resize(shape.nodes.size());
    for (std::size_t i = 0; i < shape.nodes.size(); ++i)
    {
        into[i] = shape.nodes[i].stand;
    }
    if (clip == nullptr)
    {
        return;
    }
    for (const Channel& channel : clip->channels)
    {
        Stand& node = into[static_cast<std::size_t>(channel.node)];
        const auto v = valueAt(channel, at, channel.path == Path::Turn ? 4 : 3);
        switch (channel.path)
        {
        case Path::At:
            node.at = {v[0], v[1], v[2]};
            break;
        case Path::Turn:
            node.turn = unit({v[0], v[1], v[2], v[3]});
            break;
        case Path::Size:
            node.size = {v[0], v[1], v[2]};
            break;
        }
    }
}

// To the right and forward: first the one, then the other, from what stands still.
Matrix nod(float yaw, float pitch) noexcept
{
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    const float cp = std::cos(pitch);
    const float sp = std::sin(pitch);
    return Matrix{{cy, 0.0F, -sy}, {0.0F, 1.0F, 0.0F}, {sy, 0.0F, cy}, {}} *
           Matrix{{1.0F, 0.0F, 0.0F}, {0.0F, cp, sp}, {0.0F, -sp, cp}, {}};
}

Matrix turnedAround(const Matrix& turn, V3 pivot) noexcept
{
    Matrix m = turn;
    m.at = pivot - turn.way(pivot);
    return m;
}

} // namespace

void pose(const Shape& shape, const Moving& moving, Joints& into)
{
    stand(shape, moving.now, moving.at, into.stands);
    if (moving.blend < 1.0F)
    {
        stand(shape, moving.before, moving.beforeAt, into.others);
        for (std::size_t i = 0; i < into.stands.size(); ++i)
        {
            Stand& now = into.stands[i];
            const Stand& before = into.others[i];
            now.at = mix(before.at, now.at, moving.blend);
            now.turn = between(before.turn, now.turn, moving.blend);
            now.size = mix(before.size, now.size, moving.blend);
        }
    }
    into.nodes.resize(shape.nodes.size());
    for (std::size_t i = 0; i < shape.nodes.size(); ++i)
    {
        const Node& node = shape.nodes[i];
        Matrix m = node.fixed ? *node.fixed : matrixOf(into.stands[i]);
        if (node.parent >= 0)
        {
            m = into.nodes[static_cast<std::size_t>(node.parent)] * m;
        }
        if (static_cast<int>(i) == shape.head && (moving.headYaw != 0.0F || moving.headPitch != 0.0F))
        {
            m = turnedAround(nod(moving.headYaw, moving.headPitch), m.at) * m;
        }
        into.nodes[i] = m;
    }
}

Moving movingOf(const Shape& shape, const State& state)
{
    Moving moving;
    const auto at = [](const Clip* clip, float seconds) {
        return clip == nullptr || !std::isfinite(seconds) ? 0.0F : std::clamp(seconds, 0.0F, clip->length);
    };
    moving.now = clipFor(shape, state.now.action);
    moving.before = clipFor(shape, state.before.action);
    moving.at = at(moving.now, state.now.at);
    moving.beforeAt = at(moving.before, state.before.at);
    moving.blend = std::clamp(state.blend, 0.0F, 1.0F);
    if (shape.head >= 0)
    {
        const float awake = 1.0F - std::clamp(state.asleep, 0.0F, 1.0F);
        // (A head of ours goes to its own right, and up.)
        moving.headYaw = -std::clamp(state.pose.headYaw, -0.7F, 0.7F) * awake;
        moving.headPitch = -std::clamp(state.pose.headPitch, -0.4F, 0.4F) * awake;
    }
    return moving;
}

Matrix seenAs(const Shape& shape, const State& state, const Fit& fit)
{
    const bar::buddy::Pose& p = state.pose;
    const Moving moving = movingOf(shape, state);
    // How much of it is moved by us: what it has no clip for.
    const float ours =
        mix(moving.before != nullptr ? 0.0F : 1.0F, moving.now != nullptr ? 0.0F : 1.0F, moving.blend);
    const float asleep = std::clamp(state.asleep, 0.0F, 1.0F);
    const bool sleeps = shape.clips[static_cast<std::size_t>(Action::Sleep)].has_value();
    const bool jumps = shape.clips[static_cast<std::size_t>(Action::Jump)].has_value();

    // As large as the others, and never cut.
    constexpr float kMostTall = 92.0F;
    constexpr float kMostWide = 60.0F;
    const float tall = std::max(shape.half.y * 2.0F, 0.1F);
    const float wide = std::max({shape.half.x, shape.half.z, 0.1F});
    const float size = std::min({std::clamp(fit.size, 0.5F, 1.6F), kMostTall / tall, kMostWide / wide});

    V3 shift;
    if (moving.now != nullptr)
    {
        shift = shift + moving.now->shift * moving.blend;
    }
    if (moving.before != nullptr)
    {
        shift = shift + moving.before->shift * (1.0F - moving.blend);
    }
    const float unit = shape.unit * size;
    Matrix m{{unit, 0.0F, 0.0F}, {0.0F, unit, 0.0F}, {0.0F, 0.0F, unit}, (shift - shape.middle) * unit};
    const int quarters = ((fit.quarters % 4) + 4) % 4;
    constexpr std::array<float, 4> kSines = {0.0F, 1.0F, 0.0F, -1.0F};
    const float sq = kSines[static_cast<std::size_t>(quarters)];
    const float cq = kSines[static_cast<std::size_t>((quarters + 1) % 4)];
    m = Matrix{{cq, 0.0F, -sq}, {0.0F, 1.0F, 0.0F}, {sq, 0.0F, cq}, {}} * m;

    // Its breath, its steps, its landings.
    const float step = (p.legs[0].swing - p.legs[1].swing) * 0.5F; // one side, then the other
    const float lying = std::clamp(p.lie, 0.0F, 1.0F) * (1.0F - asleep);
    float squash = 1.0F + ((std::clamp(p.squash, 0.7F, 1.3F) - 1.0F) * mix(0.6F, 1.0F, ours));
    squash *= 1.0F + (ours * ((p.breath * mix(0.012F, 0.022F, asleep)) - (0.10F * lying)));
    squash *= 1.0F - (0.10F * std::clamp(p.hit, 0.0F, 1.0F));
    const float thin = 1.0F / std::sqrt(squash);
    m = Matrix{{thin, 0.0F, 0.0F}, {0.0F, squash, 0.0F}, {0.0F, 0.0F, thin}, {}} * m;

    // Forward and back, on its feet.
    const float moves = std::clamp(state.moving, 0.0F, 1.0F);
    const float lean = (ours * ((moves * 0.24F) + (std::clamp(p.pitch, -8.0F, 8.0F) * -0.016F))) +
                       (std::clamp(p.bow, 0.0F, 1.0F) * 0.34F) +
                       (std::clamp(p.leaps, -1.0F, 1.0F) * (jumps ? 0.0F : 0.16F));
    const float look =
        shape.head < 0 ? -std::clamp(p.headPitch, -0.4F, 0.4F) * 0.25F * (1.0F - asleep) : 0.0F;
    m = nod(0.0F, lean + look) * m;

    // Where it looks: all of it turns, when it has no head of its own to turn.
    const float turns = shape.head < 0 ? -std::clamp(p.headYaw, -0.9F, 0.9F) * 0.45F * (1.0F - asleep) : 0.0F;
    m = nod(p.yaw + turns, 0.0F) * m;

    // To one side: its steps, a turn on itself, and, asleep with no clip for it, all the way down when it is
    // tall enough to lie, or leaning as a boat on the sand.
    const float middle = shape.half.y * size * squash;
    const float down = shape.half.y > std::max(shape.half.x, shape.half.z) * 1.15F ? 1.42F : 0.20F;
    const float falls = sleeps ? 0.0F : asleep * down;
    const float flops = std::clamp(p.flop, 0.0F, 1.1F) * 1.42F;
    const float ball = std::clamp(p.ball, 0.0F, 1.0F);
    const float dizzy = p.dizzy > 0.5F ? std::sin(p.spin * 1.5F) * 0.13F : 0.0F;
    const float rolls = -(p.roll + (ours * step * 0.085F) + dizzy + std::max(falls, flops) - (p.spin * ball));
    if (std::abs(rolls) > 1e-5F)
    {
        const float much = std::min(1.0F, std::max({falls / 1.42F, flops / 1.42F, ball}) * 1.6F);
        const V3 pivot{0.0F, middle * much, 0.0F};
        const float c = std::cos(rolls);
        const float s = std::sin(rolls);
        m = turnedAround({{c, s, 0.0F}, {-s, c, 0.0F}, {0.0F, 0.0F, 1.0F}, {}}, pivot) * m;
    }
    // Whatever way it is turned, it lies on the ground.
    float low = 1e30F;
    for (const V3& point : shape.outmost)
    {
        // (In units from its feet; `m` takes the model's own measures.)
        low = std::min(low, m.place((point * (1.0F / shape.unit)) + shape.middle - shift).y);
    }
    if (std::isfinite(low) && low < 1e29F)
    {
        m.at.y -= low;
    }
    const float hops = ours * (std::abs(step) * 2.6F);
    const float lift = state.now.action == Action::Jump && jumps
                           ? p.lift * 0.5F
                           : p.lift * mix(0.25F, 1.0F, std::max(ours, p.leaps));
    m.at.y += std::max(0.0F, lift + hops) + std::clamp(fit.height, -20.0F, 30.0F);

    // We look at it from a little above.
    constexpr float kFromAbove = 0.24F; // (as BuddyArt.cpp)
    const float up = std::cos(kFromAbove);
    const float in = std::sin(kFromAbove);
    return Matrix{{1.0F, 0.0F, 0.0F}, {0.0F, up, in}, {0.0F, -in, up}, {}} * m;
}

} // namespace rmw::model
