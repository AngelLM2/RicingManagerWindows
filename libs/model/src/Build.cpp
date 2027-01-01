#include "Clips.hpp"
#include "Glb.hpp"
#include "Shape.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/domain/Images.hpp"

#include <format>
#include <unordered_map>
#include <utility>

// From the file to what is drawn.
namespace rmw::model
{
namespace
{

using json::Json;

constexpr std::size_t kDrawn = 24'000; // triangles: more of them than pixels says nothing
constexpr float kTall = 60.0F;         // units, as the others are
constexpr float kWide = 33.0F;         // from its middle
constexpr std::size_t kNowhere = ~std::size_t{0};

V3 three(const std::vector<float>& values, std::size_t i) noexcept
{
    return {values[i * 3], values[(i * 3) + 1], values[(i * 3) + 2]};
}

class Builder
{
public:
    Builder(Glb glb, const Decoder& decoder, const Wishes& wishes)
        : m_glb(std::move(glb))
        , m_decoder(decoder)
        , m_wishes(wishes)
    {
    }

    Result<Model> build();

private:
    // What a material asks of the vertices that wear it.
    struct Worn
    {
        std::size_t image = kNowhere;
        std::size_t set = 0; // which of the places on a texture
        V2 offset;
        V2 scale{1.0F, 1.0F};
        float turn = 0.0F;
    };

    void note(Note what);
    void extensions();
    void nodes();
    void skins();
    void materials();
    void texture(const Json& info, Material& material, Worn& worn);
    void meshes();
    void primitive(const Json& one, int node, int skin);
    void pictures();
    void lighter();
    void measure();
    void named();
    [[nodiscard]] std::size_t weight() const noexcept;

    Glb m_glb;
    const Decoder& m_decoder;
    const Wishes& m_wishes;
    Shape m_shape;
    std::vector<int> m_nodes;          // of the file, in the shape
    std::vector<bool> m_seen;          // of the shape's: in the scene
    std::vector<std::size_t> m_source; // of the shape's: in the file
    std::vector<Worn> m_worn;
};

void Builder::note(Note what)
{
    auto& notes = m_shape.about.notes;
    if (std::ranges::find(notes, what) == notes.end())
    {
        notes.push_back(what);
    }
}

void Builder::extensions()
{
    const Json* needs = arrayIn(m_glb.json(), "extensionsRequired");
    if (needs == nullptr)
    {
        return;
    }
    for (const Json& one : *needs)
    {
        const std::string name = one.is_string() ? one.get<std::string>() : std::string();
        // What only changes how it looks can be left out.
        if (name == "KHR_mesh_quantization" || name == "KHR_texture_transform" ||
            name == "KHR_lights_punctual" || name.starts_with("KHR_materials_"))
        {
            continue;
        }
        const Problem problem = name.contains("draco") || name.contains("meshopt") ? Problem::Compressed
                                : name.contains("texture")                         ? Problem::Textures
                                                                                   : Problem::Needs;
        m_glb.bad(problem, std::string_view(name).substr(0, 64));
        return;
    }
}

void Builder::nodes()
{
    const std::size_t count = m_glb.count("nodes", limits::kModelMaxNodes);
    std::vector<std::vector<std::size_t>> children(count);
    std::vector<bool> owned(count, false);
    for (std::size_t i = 0; i < count; ++i)
    {
        const Json* node = m_glb.item("nodes", i);
        if (node == nullptr)
        {
            return;
        }
        const Json* list = arrayIn(*node, "children");
        for (std::size_t k = 0; list != nullptr && k < list->size(); ++k)
        {
            const Json& child = (*list)[k];
            const auto which = child.is_number_unsigned() ? child.get<std::uint64_t>() : ~std::uint64_t{0};
            if (which >= count || owned[static_cast<std::size_t>(which)])
            {
                m_glb.bad(Problem::Damaged, "its nodes are not a tree");
                return;
            }
            owned[static_cast<std::size_t>(which)] = true;
            children[i].push_back(static_cast<std::size_t>(which));
        }
    }
    // Every root and, after each node, its children. A node goes round when nothing leads to it.
    m_nodes.assign(count, -1);
    struct Next
    {
        std::size_t node;
        int parent;
        std::size_t depth;
    };
    std::vector<Next> next;
    for (std::size_t i = count; i-- > 0;)
    {
        if (!owned[i])
        {
            next.push_back({i, -1, 1});
        }
    }
    while (!next.empty())
    {
        const Next one = next.back();
        next.pop_back();
        if (one.depth > limits::kModelMaxDepth)
        {
            m_glb.bad(Problem::TooMuch, "its tree of nodes is too deep");
            return;
        }
        const Json& json = *m_glb.item("nodes", one.node);
        Node node;
        node.parent = one.parent;
        std::array<float, 16> m{};
        if (m_glb.numbers(json, "matrix", m))
        {
            node.fixed =
                Matrix{{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}, {m[12], m[13], m[14]}};
        }
        std::array<float, 3> at{};
        std::array<float, 4> turn{0.0F, 0.0F, 0.0F, 1.0F};
        std::array<float, 3> size{1.0F, 1.0F, 1.0F};
        m_glb.numbers(json, "translation", at);
        m_glb.numbers(json, "rotation", turn);
        m_glb.numbers(json, "scale", size);
        node.stand = {
            {at[0], at[1], at[2]}, {turn[0], turn[1], turn[2], turn[3]}, {size[0], size[1], size[2]}};
        const int mine = static_cast<int>(m_shape.nodes.size());
        m_nodes[one.node] = mine;
        m_shape.nodes.push_back(node);
        m_source.push_back(one.node);
        for (const std::size_t child : children[one.node])
        {
            next.push_back({child, mine, one.depth + 1});
        }
    }
    if (m_shape.nodes.size() != count)
    {
        m_glb.bad(Problem::Damaged, "its nodes go round");
        return;
    }
    if (!m_glb.good())
    {
        return;
    }
    // What is in the scene: its roots, and what hangs from them.
    m_seen.assign(count, false);
    const Json* scene = nullptr;
    if (m_glb.count("scenes", limits::kModelMaxNodes) > 0)
    {
        scene = m_glb.item("scenes", m_glb.index(m_glb.json(), "scene").value_or(0));
    }
    const Json* roots = scene != nullptr ? arrayIn(*scene, "nodes") : nullptr;
    for (std::size_t k = 0; roots != nullptr && k < roots->size(); ++k)
    {
        const Json& root = (*roots)[k];
        const auto which = root.is_number_unsigned() ? root.get<std::uint64_t>() : ~std::uint64_t{0};
        if (which >= count)
        {
            m_glb.bad(Problem::Damaged, "its scene");
            return;
        }
        m_seen[static_cast<std::size_t>(m_nodes[static_cast<std::size_t>(which)])] = true;
    }
    for (std::size_t i = 0; i < count; ++i)
    {
        const int parent = m_shape.nodes[i].parent;
        m_seen[i] =
            m_seen[i] || roots == nullptr || (parent >= 0 && m_seen[static_cast<std::size_t>(parent)]);
    }
}

void Builder::skins()
{
    const std::size_t count = m_glb.count("skins", limits::kModelMaxSkins);
    for (std::size_t i = 0; i < count; ++i)
    {
        const Json* one = m_glb.item("skins", i);
        const Json* joints = one != nullptr ? arrayIn(*one, "joints") : nullptr;
        if (joints == nullptr || joints->empty())
        {
            m_glb.bad(Problem::Damaged, "a skeleton");
            return;
        }
        if (joints->size() > limits::kModelMaxJoints)
        {
            m_glb.bad(Problem::TooMuch, std::format("{} joints", joints->size()));
            return;
        }
        Skin skin;
        for (const Json& joint : *joints)
        {
            const auto which = joint.is_number_unsigned() ? joint.get<std::uint64_t>() : ~std::uint64_t{0};
            if (which >= m_nodes.size())
            {
                m_glb.bad(Problem::Damaged, "a skeleton");
                return;
            }
            skin.joints.push_back(m_nodes[static_cast<std::size_t>(which)]);
        }
        skin.back.resize(skin.joints.size());
        if (const auto back = m_glb.index(*one, "inverseBindMatrices"))
        {
            const auto values = m_glb.floats(*back, {"MAT4"}, limits::kModelMaxNodes);
            if (values.size() / 16 < skin.joints.size())
            {
                m_glb.bad(Problem::Damaged, "a skeleton");
                return;
            }
            for (std::size_t k = 0; k < skin.back.size(); ++k)
            {
                const float* m = &values[k * 16];
                skin.back[k] = {
                    {m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}, {m[12], m[13], m[14]}};
            }
        }
        m_shape.skins.push_back(std::move(skin));
    }
}

void Builder::texture(const Json& info, Material& material, Worn& worn)
{
    const Json* texture = m_glb.item("textures", m_glb.index(info, "index"));
    if (texture == nullptr)
    {
        return;
    }
    const auto image = m_glb.index(*texture, "source");
    if (!image)
    {
        note(Note::NoTexture); // in a format of an extension's
        return;
    }
    worn.image = *image;
    worn.set = m_glb.index(info, "texCoord").value_or(0);
    if (const Json* more = objectIn(info, "extensions"))
    {
        if (const Json* moved = objectIn(*more, "KHR_texture_transform"))
        {
            std::array<float, 2> offset{};
            std::array<float, 2> scale{1.0F, 1.0F};
            m_glb.numbers(*moved, "offset", offset);
            m_glb.numbers(*moved, "scale", scale);
            worn.offset = {offset[0], offset[1]};
            worn.scale = {scale[0], scale[1]};
            worn.turn = m_glb.number(*moved, "rotation", 0.0F);
            worn.set = m_glb.index(*moved, "texCoord").value_or(worn.set);
        }
    }
    if (const auto which = m_glb.index(*texture, "sampler"))
    {
        const Json* sampler = m_glb.item("samplers", which);
        const auto wrap = [&](std::string_view key) {
            const auto way = sampler != nullptr ? json::intOr(*sampler, key, 10497) : 10497;
            return way == 33071 ? Wrap::Clamp : way == 33648 ? Wrap::Mirror : Wrap::Repeat;
        };
        material.across = wrap("wrapS");
        material.down = wrap("wrapT");
    }
}

void Builder::materials()
{
    m_shape.materials.emplace_back(); // what wears none
    m_worn.emplace_back();
    const std::size_t count = m_glb.count("materials", limits::kModelMaxMaterials);
    for (std::size_t i = 0; i < count; ++i)
    {
        const Json* one = m_glb.item("materials", i);
        if (one == nullptr)
        {
            return;
        }
        Material material;
        Worn worn;
        const Json* more = objectIn(*one, "extensions");
        std::array<float, 4> color{1.0F, 1.0F, 1.0F, 1.0F};
        const Json* skin = objectIn(*one, "pbrMetallicRoughness");
        std::string_view picture = "baseColorTexture";
        std::string_view factor = "baseColorFactor";
        if (const Json* old =
                more != nullptr ? objectIn(*more, "KHR_materials_pbrSpecularGlossiness") : nullptr;
            old != nullptr && (skin == nullptr || !skin->contains(picture)))
        {
            skin = old;
            picture = "diffuseTexture";
            factor = "diffuseFactor";
        }
        if (skin != nullptr)
        {
            m_glb.numbers(*skin, factor, color);
            if (const Json* info = objectIn(*skin, picture))
            {
                texture(*info, material, worn);
            }
        }
        std::array<float, 3> glow{};
        m_glb.numbers(*one, "emissiveFactor", glow);
        const bool glows = glow[0] + glow[1] + glow[2] > 0.0F;
        if (const Json* info = objectIn(*one, "emissiveTexture"); info != nullptr && glows)
        {
            // Some are nothing but light: then that picture is what is seen. Otherwise it is left out.
            if (worn.image == kNowhere && color[0] + color[1] + color[2] < 0.05F)
            {
                texture(*info, material, worn);
                color = {glow[0], glow[1], glow[2], color[3]};
                material.unlit = true;
            }
            glow = {};
        }
        const auto part = [](float v) { return std::clamp(v, 0.0F, 1.0F); };
        material.color = {part(color[0]), part(color[1]), part(color[2])};
        material.alpha = part(color[3]);
        material.glow = {part(glow[0]), part(glow[1]), part(glow[2])};
        const std::string cover = json::stringOr(*one, "alphaMode", "OPAQUE");
        material.cover = cover == "MASK" ? Cover::Mask : cover == "BLEND" ? Cover::Veil : Cover::Solid;
        material.cutoff = m_glb.number(*one, "alphaCutoff", 0.5F);
        material.twoSided = json::boolOr(*one, "doubleSided", false);
        if (more != nullptr)
        {
            material.unlit = material.unlit || more->contains("KHR_materials_unlit");
            const Json* glass = objectIn(*more, "KHR_materials_transmission");
            if (glass != nullptr && material.cover == Cover::Solid &&
                m_glb.number(*glass, "transmissionFactor", 0.0F) > 0.5F)
            {
                material.cover = Cover::Veil;
                material.alpha = 0.45F;
            }
        }
        m_shape.materials.push_back(material);
        m_worn.push_back(worn);
    }
}

void Builder::primitive(const Json& one, int node, int skin)
{
    const Json* attributes = objectIn(one, "attributes");
    if (attributes == nullptr)
    {
        m_glb.bad(Problem::Damaged, "a surface");
        return;
    }
    if (const Json* more = objectIn(one, "extensions");
        more != nullptr && more->contains("KHR_draco_mesh_compression"))
    {
        m_glb.bad(Problem::Compressed, "Draco");
        return;
    }
    const std::size_t mode = m_glb.index(one, "mode").value_or(4);
    if (mode < 4)
    {
        note(Note::LinesIgnored);
        return;
    }
    const auto where = m_glb.index(*attributes, "POSITION");
    if (!where || mode > 6)
    {
        m_glb.bad(Problem::Damaged, "a surface");
        return;
    }
    if (const Json* morphs = arrayIn(one, "targets"); morphs != nullptr && !morphs->empty())
    {
        note(Note::MorphsIgnored);
    }
    Shape& s = m_shape;
    Piece piece;
    piece.node = node;
    piece.firstVertex = static_cast<std::uint32_t>(s.at.size());
    piece.firstTriangle = static_cast<std::uint32_t>(s.triangles.size());
    const auto material = m_glb.index(one, "material");
    if (!m_glb.good() || (material && *material + 1 >= s.materials.size()))
    {
        m_glb.bad(Problem::Damaged, "a material");
        return;
    }
    piece.material = material ? static_cast<int>(*material + 1) : 0;
    const Worn& worn = m_worn[static_cast<std::size_t>(piece.material)];

    const auto places = m_glb.floats(*where, {"VEC3"}, limits::kModelMaxVertices - s.at.size());
    if (!m_glb.good())
    {
        return;
    }
    const std::size_t count = places.size() / 3;
    const std::size_t whole = s.at.size() + count;
    // As many of anything else as there are places.
    const auto wrong = [&](std::size_t elements) {
        if (m_glb.good() && elements != count)
        {
            m_glb.bad(Problem::Damaged, "a surface");
        }
        return !m_glb.good();
    };
    for (std::size_t i = 0; i < count; ++i)
    {
        s.at.push_back(three(places, i));
    }
    s.normal.resize(whole);
    if (const auto which = m_glb.index(*attributes, "NORMAL"))
    {
        const auto normals = m_glb.floats(*which, {"VEC3"}, count);
        if (wrong(normals.size() / 3))
        {
            return;
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            s.normal[piece.firstVertex + i] = three(normals, i);
        }
    }
    else
    {
        piece.faceted = true;
    }
    s.uv.resize(whole);
    if (worn.image != kNowhere)
    {
        if (const auto which = m_glb.index(*attributes, std::format("TEXCOORD_{}", worn.set)))
        {
            const auto uvs = m_glb.floats(*which, {"VEC2"}, count);
            if (wrong(uvs.size() / 2))
            {
                return;
            }
            const float c = std::cos(worn.turn);
            const float n = std::sin(worn.turn);
            for (std::size_t i = 0; i < count; ++i)
            {
                const float u = uvs[i * 2] * worn.scale.x;
                const float v = uvs[(i * 2) + 1] * worn.scale.y;
                const V2 moved{(c * u) + (n * v) + worn.offset.x, (c * v) - (n * u) + worn.offset.y};
                // (Past this there is no place on a picture left to tell from the next.)
                if (std::abs(moved.x) < 65'536.0F && std::abs(moved.y) < 65'536.0F)
                {
                    s.uv[piece.firstVertex + i] = moved;
                }
            }
        }
    }
    const auto colors = m_glb.index(*attributes, "COLOR_0");
    if (colors || !s.color.empty())
    {
        s.color.resize(whole, {1.0F, 1.0F, 1.0F, 1.0F});
    }
    if (colors)
    {
        const std::size_t parts = m_glb.type(*colors) == "VEC3" ? 3 : 4;
        const auto values = m_glb.floats(*colors, {"VEC3", "VEC4"}, count);
        if (wrong(values.size() / parts))
        {
            return;
        }
        for (std::size_t i = 0; i < count; ++i)
        {
            for (std::size_t k = 0; k < parts; ++k)
            {
                s.color[piece.firstVertex + i][k] = std::clamp(values[(i * parts) + k], 0.0F, 1.0F);
            }
        }
    }
    const auto joints = m_glb.index(*attributes, "JOINTS_0");
    const auto weights = m_glb.index(*attributes, "WEIGHTS_0");
    if (skin >= 0 && joints && weights)
    {
        piece.skin = skin;
        s.joints.resize(whole);
        s.weights.resize(whole);
        const auto which = m_glb.integers(*joints, "VEC4", count);
        const auto much = m_glb.floats(*weights, {"VEC4"}, count);
        if (wrong(which.size() / 4) || wrong(much.size() / 4))
        {
            return;
        }
        const std::size_t most = s.skins[static_cast<std::size_t>(skin)].joints.size();
        for (std::size_t i = 0; i < count; ++i)
        {
            auto& to = s.weights[piece.firstVertex + i];
            float all = 0.0F;
            for (std::size_t k = 0; k < 4; ++k)
            {
                const float weight = std::clamp(much[(i * 4) + k], 0.0F, 1.0F);
                const std::uint32_t joint = which[(i * 4) + k];
                if (weight > 0.0F && joint >= most)
                {
                    m_glb.bad(Problem::Damaged, "a skeleton");
                    return;
                }
                to[k] = weight;
                s.joints[piece.firstVertex + i][k] = static_cast<std::uint16_t>(weight > 0.0F ? joint : 0);
                all += weight;
            }
            for (float& weight : to)
            {
                weight = all > 1e-6F ? weight / all : 0.0F;
            }
            to[0] = all > 1e-6F ? to[0] : 1.0F;
        }
    }
    std::vector<std::uint32_t> order;
    const std::size_t room = (limits::kModelMaxTriangles - s.triangles.size()) * 3;
    if (const auto which = m_glb.index(one, "indices"))
    {
        order = m_glb.integers(*which, "SCALAR", room);
        if (!m_glb.good())
        {
            return;
        }
        if (std::ranges::any_of(order, [count](std::uint32_t i) { return i >= count; }))
        {
            m_glb.bad(Problem::Damaged, "a surface");
            return;
        }
    }
    const std::size_t corners = order.empty() ? count : order.size();
    const std::size_t steps = mode == 4 ? corners / 3 : corners < 3 ? 0 : corners - 2;
    if (!m_glb.good() || steps > limits::kModelMaxTriangles - s.triangles.size())
    {
        m_glb.bad(Problem::TooMuch, "triangles");
        return;
    }
    const auto corner = [&](std::size_t i) {
        return piece.firstVertex + (order.empty() ? static_cast<std::uint32_t>(i) : order[i]);
    };
    for (std::size_t i = 0; i < steps; ++i)
    {
        const std::array<std::uint32_t, 3> triangle =
            mode == 4   ? std::array{corner(i * 3), corner((i * 3) + 1), corner((i * 3) + 2)}
            : mode == 5 ? std::array{corner(i), corner(i + 1 + (i % 2)), corner(i + 2 - (i % 2))}
                        : std::array{corner(i + 1), corner(i + 2), corner(0)};
        if (triangle[0] != triangle[1] && triangle[1] != triangle[2] && triangle[0] != triangle[2])
        {
            s.triangles.push_back(triangle);
        }
    }
    piece.vertices = static_cast<std::uint32_t>(count);
    piece.triangles = static_cast<std::uint32_t>(s.triangles.size()) - piece.firstTriangle;
    if (s.pieces.size() >= limits::kModelMaxPieces)
    {
        m_glb.bad(Problem::TooMuch, "pieces");
        return;
    }
    s.pieces.push_back(piece);
}

void Builder::meshes()
{
    std::size_t asked = 0; // (also of what is not drawn)
    for (std::size_t i = 0; i < m_shape.nodes.size() && m_glb.good(); ++i)
    {
        const Json& node = *m_glb.item("nodes", m_source[i]);
        const auto which = m_glb.index(node, "mesh");
        if (!which || !m_seen[i])
        {
            continue;
        }
        const Json* mesh = m_glb.item("meshes", which);
        const auto skin = m_glb.index(node, "skin");
        const Json* surfaces = mesh != nullptr ? arrayIn(*mesh, "primitives") : nullptr;
        if (surfaces == nullptr || (skin && *skin >= m_shape.skins.size()))
        {
            m_glb.bad(Problem::Damaged, "a surface");
            return;
        }
        for (const Json& one : *surfaces)
        {
            if (++asked > limits::kModelMaxPieces * 4)
            {
                m_glb.bad(Problem::TooMuch, "pieces");
                return;
            }
            primitive(one, static_cast<int>(i), skin ? static_cast<int>(*skin) : -1);
            if (!m_glb.good())
            {
                return;
            }
        }
    }
    if (m_glb.good() && m_shape.triangles.empty())
    {
        m_glb.bad(Problem::Nothing, {});
    }
    // (Filled only from the first that needed them on: the same length for all.)
    Shape& s = m_shape;
    if (!s.color.empty())
    {
        s.color.resize(s.at.size(), {1.0F, 1.0F, 1.0F, 1.0F});
    }
    if (!s.weights.empty())
    {
        s.joints.resize(s.at.size());
        s.weights.resize(s.at.size());
    }
}

// Half as large: each pixel the mean of four, in light, and what is not there gives no color.
std::vector<std::uint32_t> halved(const std::uint32_t* from, int width, int height, int& toWidth,
                                  int& toHeight)
{
    toWidth = std::max(1, width / 2);
    toHeight = std::max(1, height / 2);
    std::vector<std::uint32_t> to(static_cast<std::size_t>(toWidth) * static_cast<std::size_t>(toHeight));
    for (int y = 0; y < toHeight; ++y)
    {
        for (int x = 0; x < toWidth; ++x)
        {
            std::array<float, 3> sum{};
            std::array<float, 3> plain{};
            float there = 0.0F;
            for (int k = 0; k < 4; ++k)
            {
                const int px = std::min((x * 2) + (k & 1), width - 1);
                const int py = std::min((y * 2) + (k >> 1), height - 1);
                const std::uint32_t c =
                    from[(static_cast<std::size_t>(py) * static_cast<std::size_t>(width)) +
                         static_cast<std::size_t>(px)];
                const auto a = static_cast<float>(c >> 24U);
                there += a;
                for (std::size_t i = 0; i < 3; ++i)
                {
                    const auto v = static_cast<float>((c >> (8U * i)) & 0xFFU);
                    sum[i] += v * v * a;
                    plain[i] += v * v;
                }
            }
            std::uint32_t c = static_cast<std::uint32_t>((there * 0.25F) + 0.5F) << 24U;
            for (std::size_t i = 0; i < 3; ++i)
            {
                const float v = std::sqrt(there > 0.0F ? sum[i] / there : plain[i] * 0.25F);
                c |= std::min(255U, static_cast<std::uint32_t>(v + 0.5F)) << (8U * i);
            }
            to[(static_cast<std::size_t>(y) * static_cast<std::size_t>(toWidth)) +
               static_cast<std::size_t>(x)] = c;
        }
    }
    return to;
}

void Builder::pictures()
{
    // Only what something wears.
    std::vector<bool> worn(m_shape.materials.size(), false);
    for (const Piece& piece : m_shape.pieces)
    {
        worn[static_cast<std::size_t>(piece.material)] = true;
    }
    std::vector<std::size_t> images;
    for (std::size_t i = 0; i < worn.size(); ++i)
    {
        if (worn[i] && m_worn[i].image != kNowhere &&
            std::ranges::find(images, m_worn[i].image) == images.end())
        {
            images.push_back(m_worn[i].image);
        }
    }
    if (images.size() > limits::kModelMaxTextures)
    {
        m_glb.bad(Problem::TooMuch, std::format("{} pictures", images.size()));
        return;
    }
    // It is small on the screen: the more pictures, the less of each is seen.
    const std::uint32_t enough = images.size() <= 2 ? 512 : images.size() <= 8 ? 256 : 128;
    for (const std::size_t image : images)
    {
        const Json* one = m_glb.item("images", image);
        if (one == nullptr)
        {
            return;
        }
        if (one->contains("uri"))
        {
            m_glb.bad(Problem::Outside, {});
            return;
        }
        const auto view = m_glb.index(*one, "bufferView");
        const auto file = view ? m_glb.view(*view) : std::span<const std::byte>();
        if (!m_glb.good())
        {
            return;
        }
        const auto size = domain::rasterImageSize(file);
        if (size &&
            (size->width > limits::kModelMaxTextureSide || size->height > limits::kModelMaxTextureSide))
        {
            m_glb.bad(Problem::TooMuch, std::format("a picture of {} x {}", size->width, size->height));
            return;
        }
        if (!size || size->width == 0 || size->height == 0 || !m_decoder)
        {
            note(Note::NoTexture);
            continue;
        }
        auto opened = m_decoder(file, enough);
        if (!opened || opened->width == 0 || opened->height == 0 ||
            opened->width > limits::kModelMaxTextureSide || opened->height > limits::kModelMaxTextureSide ||
            opened->bgra.size() != static_cast<std::size_t>(opened->width) * opened->height)
        {
            note(Note::NoTexture);
            continue;
        }
        Texture texture;
        int width = static_cast<int>(opened->width);
        int height = static_cast<int>(opened->height);
        std::vector<std::uint32_t> level = std::move(opened->bgra);
        while (true)
        {
            if (std::max(width, height) <= static_cast<int>(enough))
            {
                texture.levels.push_back({texture.bgra.size(), width, height});
                texture.bgra.insert(texture.bgra.end(), level.begin(), level.end());
            }
            if (width == 1 && height == 1)
            {
                break;
            }
            int toWidth = 1;
            int toHeight = 1;
            level = halved(level.data(), width, height, toWidth, toHeight);
            width = toWidth;
            height = toHeight;
        }
        texture.bgra.shrink_to_fit();
        for (std::size_t i = 0; i < m_worn.size(); ++i)
        {
            if (m_worn[i].image == image)
            {
                m_shape.materials[i].texture = static_cast<int>(m_shape.textures.size());
            }
        }
        m_shape.textures.push_back(std::move(texture));
    }
}

// More triangles than can be told apart at its size: what falls in the same small cube becomes one point. The
// cubes grow until few enough are left. Then only the vertices that are still needed stay.
void Builder::lighter()
{
    Shape& s = m_shape;
    s.about.triangles = s.triangles.size();
    std::vector<std::uint32_t> same(s.at.size());
    for (std::size_t i = 0; i < same.size(); ++i)
    {
        same[i] = static_cast<std::uint32_t>(i);
    }
    const auto left = [&] {
        return static_cast<std::size_t>(std::ranges::count_if(s.triangles, [&](const auto& t) {
            return same[t[0]] != same[t[1]] && same[t[1]] != same[t[2]] && same[t[0]] != same[t[2]];
        }));
    };
    if (s.triangles.size() > kDrawn)
    {
        note(Note::Lighter);
        Joints joints;
        pose(s, {}, joints);
        // Where each stands at rest, as far as its size goes: what moves it stays what it was.
        float tall = 0.0F;
        std::vector<V3> places(s.at.size());
        std::vector<std::uint32_t> mover(s.at.size());
        for (std::size_t p = 0; p < s.pieces.size(); ++p)
        {
            const Piece& piece = s.pieces[p];
            for (std::size_t i = piece.firstVertex; i < std::size_t{piece.firstVertex} + piece.vertices; ++i)
            {
                places[i] = piece.skin >= 0
                                ? s.at[i]
                                : joints.nodes[static_cast<std::size_t>(piece.node)].place(s.at[i]);
                mover[i] = piece.skin >= 0 ? static_cast<std::uint32_t>(piece.skin)
                                           : static_cast<std::uint32_t>(piece.node) + 0x10000U;
            }
        }
        V3 low{1e30F, 1e30F, 1e30F};
        V3 high{-1e30F, -1e30F, -1e30F};
        for (V3& p : places)
        {
            p = finite(p) ? p : V3{};
            low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
        }
        tall = std::max({high.x - low.x, high.y - low.y, high.z - low.z});
        float cell = tall / 400.0F;
        for (int again = 0; again < 24 && cell > 0.0F && std::isfinite(cell); ++again)
        {
            std::unordered_map<std::uint64_t, std::uint32_t> cells;
            cells.reserve(kDrawn);
            const auto step = [&](float v, float from) {
                return static_cast<std::uint64_t>(std::clamp((v - from) / cell, 0.0F, 1023.0F));
            };
            for (std::size_t i = 0; i < places.size(); ++i)
            {
                const V3& p = places[i];
                const std::uint64_t key = (std::uint64_t{mover[i]} << 32U) | (step(p.x, low.x) << 20U) |
                                          (step(p.y, low.y) << 10U) | step(p.z, low.z);
                same[i] = cells.try_emplace(key, static_cast<std::uint32_t>(i)).first->second;
            }
            const std::size_t now = left();
            if (now <= kDrawn)
            {
                break;
            }
            cell *= std::max(1.12F, std::sqrt(static_cast<float>(now) / static_cast<float>(kDrawn)));
        }
        // One place for all that share a cube, and the same bones: no crack opens between them.
        std::vector<V3> sum(s.at.size());
        std::vector<float> many(s.at.size());
        for (std::size_t i = 0; i < s.at.size(); ++i)
        {
            sum[same[i]] = sum[same[i]] + s.at[i];
            many[same[i]] += 1.0F;
        }
        for (std::size_t i = 0; i < s.at.size(); ++i)
        {
            s.at[i] = sum[same[i]] * (1.0F / many[same[i]]);
            if (!s.weights.empty())
            {
                s.weights[i] = s.weights[same[i]];
                s.joints[i] = s.joints[same[i]];
            }
        }
    }
    // Of the vertices in one cube, those that look the same become one.
    const bool fewer = s.triangles.size() > kDrawn;
    const auto look = [&](std::uint32_t i, std::uint32_t piece) {
        const auto fine = [](float v, float steps) {
            return static_cast<std::uint64_t>(
                static_cast<std::int64_t>(std::floor(std::clamp(v, -4e6F, 4e6F) * steps)));
        };
        std::uint64_t key = 1469598103934665603ULL;
        for (const std::uint64_t part :
             {std::uint64_t{fewer ? same[i] : i}, std::uint64_t{piece},
              fine(s.normal[i].x, fewer ? 2.5F : 0.0F), fine(s.normal[i].y, fewer ? 2.5F : 0.0F),
              fine(s.normal[i].z, fewer ? 2.5F : 0.0F), fine(s.uv[i].x, fewer ? 96.0F : 0.0F),
              fine(s.uv[i].y, fewer ? 96.0F : 0.0F)})
        {
            key = (key ^ part) * 1099511628211ULL;
            key ^= key >> 29U;
        }
        return key;
    };
    Shape kept;
    std::vector<std::uint32_t> where(s.at.size(), ~0U);
    for (std::size_t p = 0; p < s.pieces.size(); ++p)
    {
        Piece piece = s.pieces[p];
        std::unordered_map<std::uint64_t, std::uint32_t> looks;
        const std::size_t from = piece.firstTriangle;
        const std::size_t to = from + piece.triangles;
        piece.firstTriangle = static_cast<std::uint32_t>(kept.triangles.size());
        piece.firstVertex = static_cast<std::uint32_t>(kept.at.size());
        for (std::size_t t = from; t < to; ++t)
        {
            auto triangle = s.triangles[t];
            if (fewer && (same[triangle[0]] == same[triangle[1]] || same[triangle[1]] == same[triangle[2]] ||
                          same[triangle[0]] == same[triangle[2]]))
            {
                continue;
            }
            for (std::uint32_t& i : triangle)
            {
                if (where[i] == ~0U)
                {
                    const auto next = static_cast<std::uint32_t>(kept.at.size());
                    where[i] =
                        fewer ? looks.try_emplace(look(i, static_cast<std::uint32_t>(p)), next).first->second
                              : next;
                    if (where[i] == next)
                    {
                        kept.at.push_back(s.at[i]);
                        kept.normal.push_back(s.normal[i]);
                        kept.uv.push_back(s.uv[i]);
                        if (!s.color.empty())
                        {
                            kept.color.push_back(s.color[i]);
                        }
                        if (!s.weights.empty())
                        {
                            kept.weights.push_back(s.weights[i]);
                            kept.joints.push_back(s.joints[i]);
                        }
                    }
                }
                i = where[i];
            }
            kept.triangles.push_back(triangle);
        }
        piece.triangles = static_cast<std::uint32_t>(kept.triangles.size()) - piece.firstTriangle;
        piece.vertices = static_cast<std::uint32_t>(kept.at.size()) - piece.firstVertex;
        if (piece.triangles > 0)
        {
            kept.pieces.push_back(piece);
        }
    }
    const auto take = [](auto& to, auto& from) {
        to = std::move(from);
        to.shrink_to_fit();
    };
    take(s.triangles, kept.triangles);
    take(s.pieces, kept.pieces);
    take(s.at, kept.at);
    take(s.normal, kept.normal);
    take(s.uv, kept.uv);
    take(s.color, kept.color);
    take(s.weights, kept.weights);
    take(s.joints, kept.joints);
    s.about.drawn = s.triangles.size();
    if (s.textures.empty())
    {
        s.uv = {};
    }
}

// How it stands when nothing happens says how large it is: that is how it is seen the most.
void Builder::measure()
{
    Shape& s = m_shape;
    const Moving standing{.now = clipFor(s, Action::Idle)};
    const Box box = boxOf(s, standing);
    const V3 size = box.high - box.low;
    const float most = std::max({size.x, size.y, size.z});
    if (!(most > 1e-12F) || !(most < 1e25F))
    {
        m_glb.bad(Problem::Nothing, "it has no size");
        return;
    }
    s.middle = {(box.low.x + box.high.x) * 0.5F, box.low.y, (box.low.z + box.high.z) * 0.5F};
    s.unit = std::min(kTall / std::max(size.y, most * 1e-3F),
                      kWide * 2.0F / std::max({size.x, size.z, most * 1e-3F}));
    s.half = size * (0.5F * s.unit);

    // Its outermost points, in as many directions as it takes to roll without sinking.
    constexpr int kAround = 24;
    constexpr int kUp = 9;
    std::vector<V3> ways;
    for (int i = 0; i < kAround; ++i)
    {
        for (int k = 0; k < kUp; ++k)
        {
            const float around = 6.2831853F * static_cast<float>(i) / static_cast<float>(kAround);
            const float up = 3.14159265F * ((static_cast<float>(k) / static_cast<float>(kUp - 1)) - 0.5F);
            ways.push_back({std::cos(around) * std::cos(up), std::sin(up), std::sin(around) * std::cos(up)});
        }
    }
    std::vector<float> far(ways.size(), -1e30F);
    s.outmost.assign(ways.size(), {});
    eachPlace(s, standing, [&](V3 p) {
        const V3 seen = (p - s.middle) * s.unit;
        for (std::size_t i = 0; i < ways.size(); ++i)
        {
            const float there = dot(seen, ways[i]);
            if (there > far[i])
            {
                far[i] = there;
                s.outmost[i] = seen;
            }
        }
    });
}

void Builder::named()
{
    const Json& file = m_glb.json();
    if (const Json* asset = objectIn(file, "asset"))
    {
        if (const Json* extras = objectIn(*asset, "extras"))
        {
            m_shape.about.name = shortText(json::stringOr(*extras, "title", ""));
        }
    }
    int heads = 0;
    for (std::size_t i = 0; i < m_shape.nodes.size(); ++i)
    {
        const std::string name = json::stringOr(*m_glb.item("nodes", m_source[i]), "name", "");
        if (m_seen[i] && namesHead(name))
        {
            ++heads;
            m_shape.head = static_cast<int>(i);
        }
    }
    m_shape.head = heads == 1 ? m_shape.head : -1;
}

std::size_t Builder::weight() const noexcept
{
    const auto of = [](const auto& list) { return list.capacity() * sizeof(list[0]); };
    const Shape& s = m_shape;
    std::size_t bytes = of(s.nodes) + of(s.triangles) + of(s.at) + of(s.normal) + of(s.uv) + of(s.color) +
                        of(s.joints) + of(s.weights) + of(s.outmost);
    for (const Texture& texture : s.textures)
    {
        bytes += of(texture.bgra);
    }
    for (const auto& clip : s.clips)
    {
        for (std::size_t i = 0; clip && i < clip->channels.size(); ++i)
        {
            bytes += sizeof(Channel) + of(clip->channels[i].times) + of(clip->channels[i].values);
        }
    }
    return bytes;
}

Result<Model> Builder::build()
{
    using Step = void (Builder::*)();
    for (const Step step : {&Builder::extensions, &Builder::nodes, &Builder::skins, &Builder::materials,
                            &Builder::meshes, &Builder::pictures, &Builder::named, &Builder::lighter})
    {
        (this->*step)();
        if (!m_glb.good())
        {
            return std::unexpected(m_glb.trouble());
        }
    }
    readClips(m_glb, m_wishes, m_nodes, m_shape);
    if (m_glb.good())
    {
        measure();
    }
    if (!m_glb.good())
    {
        return std::unexpected(m_glb.trouble());
    }
    steadyClips(m_shape);
    m_shape.about.bytes = weight();
    return Model(std::make_shared<const Shape>(std::move(m_shape)));
}

} // namespace

Model::Model(std::shared_ptr<const Shape> shape) noexcept
    : m_shape(std::move(shape))
{
}

const About& Model::about() const noexcept
{
    return m_shape->about;
}

bool Model::has(Action action) const noexcept
{
    const auto i = static_cast<std::size_t>(action);
    return i < kActions && m_shape->clips[i].has_value();
}

Result<Model> load(std::span<const std::byte> file, const Decoder& decoder, const Wishes& wishes)
{
    auto glb = Glb::open(file);
    if (!glb)
    {
        return std::unexpected(std::move(glb.error()));
    }
    return Builder(std::move(*glb), decoder, wishes).build();
}

} // namespace rmw::model
