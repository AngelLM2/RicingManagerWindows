#pragma once

#include "rmw/json/Json.hpp"
#include "rmw/model/Model.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <span>
#include <string>
#include <utility>
#include <vector>

// 3D models made here, for the tests of rmw::model: a rocket, a paper boat and a small robot with a skeleton
// and movements of its own. Simple shapes of ours, written as the .glb files anyone could bring.
namespace rmw::test
{

using json::Json;
using Point = std::array<float, 3>;
using Quat = std::array<float, 4>;

// Puts a .glb together, piece by piece. `json` is open to whoever wants to spoil it.
struct GlbWriter
{
    Json json = {{"asset", {{"version", "2.0"}}},
                 {"buffers", Json::array({Json::object()})},
                 {"bufferViews", Json::array()},
                 {"accessors", Json::array()},
                 {"nodes", Json::array()},
                 {"meshes", Json::array()},
                 {"materials", Json::array()},
                 {"scenes", Json::array({{{"nodes", Json::array()}}})},
                 {"scene", 0}};
    std::vector<std::byte> bytes;

    std::size_t view(const void* data, std::size_t size)
    {
        bytes.resize((bytes.size() + 3) / 4 * 4);
        json["bufferViews"].push_back({{"buffer", 0}, {"byteOffset", bytes.size()}, {"byteLength", size}});
        const auto* from = static_cast<const std::byte*>(data);
        bytes.insert(bytes.end(), from, from + size);
        return json["bufferViews"].size() - 1;
    }
    template <class T>
    std::size_t numbers(const std::vector<T>& values, const char* type, std::size_t parts, int kind)
    {
        const std::size_t where = view(values.data(), values.size() * sizeof(T));
        json["accessors"].push_back({{"bufferView", where},
                                     {"componentType", kind},
                                     {"count", values.size() / parts},
                                     {"type", type}});
        return json["accessors"].size() - 1;
    }
    std::size_t floats(const std::vector<float>& values, const char* type, std::size_t parts)
    {
        return numbers(values, type, parts, 5126);
    }
    std::size_t material(Point color, bool twoSided = false)
    {
        json["materials"].push_back(
            {{"pbrMetallicRoughness", {{"baseColorFactor", {color[0], color[1], color[2], 1.0}}}},
             {"doubleSided", twoSided}});
        return json["materials"].size() - 1;
    }
    std::size_t node(Json node, bool root = true)
    {
        json["nodes"].push_back(std::move(node));
        const std::size_t i = json["nodes"].size() - 1;
        if (root)
        {
            json["scenes"][0]["nodes"].push_back(i);
        }
        return i;
    }

    [[nodiscard]] static std::vector<std::byte> wrap(std::string text, std::vector<std::byte> bin)
    {
        text.resize((text.size() + 3) / 4 * 4, ' ');
        bin.resize((bin.size() + 3) / 4 * 4);
        std::vector<std::byte> file;
        const auto put = [&file](std::uint32_t v) {
            std::array<std::byte, 4> four{};
            std::memcpy(four.data(), &v, 4);
            file.insert(file.end(), four.begin(), four.end());
        };
        const bool has = !bin.empty();
        put(0x46546C67U);
        put(2);
        put(static_cast<std::uint32_t>(12 + 8 + text.size() + (has ? 8 + bin.size() : 0)));
        put(static_cast<std::uint32_t>(text.size()));
        put(0x4E4F534AU);
        for (const char c : text)
        {
            file.push_back(static_cast<std::byte>(c));
        }
        if (has)
        {
            put(static_cast<std::uint32_t>(bin.size()));
            put(0x004E4942U);
            file.insert(file.end(), bin.begin(), bin.end());
        }
        return file;
    }
    [[nodiscard]] std::vector<std::byte> file() const
    {
        Json whole = json;
        if (!whole["buffers"][0].contains("byteLength"))
        {
            whole["buffers"][0]["byteLength"] = bytes.size();
        }
        return wrap(whole.dump(), bytes);
    }
};

// A surface on its way to a file.
struct Surface
{
    std::vector<float> at;
    std::vector<float> normal;
    std::vector<float> uv;
    std::vector<std::uint16_t> joints;
    std::vector<float> weights;
    std::vector<std::uint32_t> order;

    [[nodiscard]] std::size_t count() const { return at.size() / 3; }
    void grid(std::size_t from, std::size_t rows, std::size_t columns)
    {
        for (std::size_t r = 0; r + 1 < rows; ++r)
        {
            for (std::size_t c = 0; c + 1 < columns; ++c)
            {
                const auto a = static_cast<std::uint32_t>(from + (r * columns) + c);
                const auto b = a + static_cast<std::uint32_t>(columns);
                order.insert(order.end(), {a, a + 1, b, b, a + 1, b + 1});
            }
        }
    }
    void vertex(Point p, Point n, int joint = -1)
    {
        at.insert(at.end(), p.begin(), p.end());
        normal.insert(normal.end(), n.begin(), n.end());
        if (joint >= 0)
        {
            joints.insert(joints.end(), {static_cast<std::uint16_t>(joint), 0, 0, 0});
            weights.insert(weights.end(), {1.0F, 0.0F, 0.0F, 0.0F});
        }
    }
    // A ball when `round` is 1, a box with soft edges as it goes to 0.
    void block(Point middle, Point half, float round, int joint = -1, std::size_t fine = 24)
    {
        const std::size_t from = count();
        const auto bent = [](float v, float much) { return std::copysign(std::pow(std::abs(v), much), v); };
        const std::size_t columns = fine + 1;
        const std::size_t rows = (fine / 2) + 1;
        for (std::size_t r = 0; r < rows; ++r)
        {
            const float up = 3.14159265F * ((static_cast<float>(r) / static_cast<float>(rows - 1)) - 0.5F);
            for (std::size_t c = 0; c < columns; ++c)
            {
                const float around = -6.2831853F * static_cast<float>(c) / static_cast<float>(fine);
                const Point way{bent(std::cos(up), round) * bent(std::cos(around), round),
                                bent(std::sin(up), round),
                                bent(std::cos(up), round) * bent(std::sin(around), round)};
                const float sharp = (2.0F / round) - 1.0F;
                Point n{bent(way[0], sharp) / half[0], bent(way[1], sharp) / half[1],
                        bent(way[2], sharp) / half[2]};
                const float length = std::sqrt((n[0] * n[0]) + (n[1] * n[1]) + (n[2] * n[2])) + 1e-12F;
                n = {n[0] / length, n[1] / length, n[2] / length};
                vertex({middle[0] + (way[0] * half[0]), middle[1] + (way[1] * half[1]),
                        middle[2] + (way[2] * half[2])},
                       n, joint);
            }
        }
        grid(from, rows, columns);
    }
    // Turned on a lathe: how wide it is at each height.
    void turned(const std::vector<std::array<float, 2>>& wide, std::size_t fine = 40)
    {
        const std::size_t from = count();
        for (std::size_t r = 0; r < wide.size(); ++r)
        {
            const auto& below = wide[r == 0 ? 0 : r - 1];
            const auto& above = wide[std::min(r + 1, wide.size() - 1)];
            const float dy = above[1] - below[1];
            const float dr = above[0] - below[0];
            const float length = std::sqrt((dy * dy) + (dr * dr)) + 1e-9F;
            for (std::size_t c = 0; c <= fine; ++c)
            {
                const float around = -6.2831853F * static_cast<float>(c) / static_cast<float>(fine);
                vertex({wide[r][0] * std::cos(around), wide[r][1], wide[r][0] * std::sin(around)},
                       {std::cos(around) * dy / length, -dr / length, std::sin(around) * dy / length});
            }
        }
        grid(from, wide.size(), fine + 1);
    }

    Json to(GlbWriter& glb, std::size_t material) const
    {
        Json one = {{"attributes", {{"POSITION", glb.floats(at, "VEC3", 3)}}},
                    {"indices", glb.numbers(order, "SCALAR", 1, 5125)},
                    {"material", material}};
        if (!normal.empty())
        {
            one["attributes"]["NORMAL"] = glb.floats(normal, "VEC3", 3);
        }
        if (!uv.empty())
        {
            one["attributes"]["TEXCOORD_0"] = glb.floats(uv, "VEC2", 2);
        }
        if (!joints.empty())
        {
            one["attributes"]["JOINTS_0"] = glb.numbers(joints, "VEC4", 4, 5123);
            one["attributes"]["WEIGHTS_0"] = glb.floats(weights, "VEC4", 4);
        }
        return one;
    }
};

// The start of a PNG, which says its size, and after it the plain pixels: what `openPicture` opens.
inline std::vector<std::byte> picture(std::uint32_t width, std::uint32_t height,
                                      const std::function<std::uint32_t(std::uint32_t, std::uint32_t)>& color)
{
    constexpr std::array<std::uint8_t, 16> kStart = {0x89, 'P', 'N', 'G', 13,  10,  26,  10,
                                                     0,    0,   0,   13,  'I', 'H', 'D', 'R'};
    std::vector<std::byte> file;
    for (const std::uint8_t b : kStart)
    {
        file.push_back(static_cast<std::byte>(b));
    }
    for (const std::uint32_t side : {width, height})
    {
        for (int shift = 24; shift >= 0; shift -= 8)
        {
            file.push_back(static_cast<std::byte>((side >> static_cast<unsigned>(shift)) & 0xFFU));
        }
    }
    for (const int b : {8, 6, 0, 0, 0, 0, 0, 0, 0}) // and a checksum no one asks for
    {
        file.push_back(static_cast<std::byte>(b));
    }
    for (std::uint32_t y = 0; y < height; ++y)
    {
        for (std::uint32_t x = 0; x < width; ++x)
        {
            const std::uint32_t c = color(x, y);
            for (unsigned shift = 0; shift < 32; shift += 8)
            {
                file.push_back(static_cast<std::byte>((c >> shift) & 0xFFU));
            }
        }
    }
    return file;
}
inline Result<model::Bitmap> openPicture(std::span<const std::byte> file, std::uint32_t /*enough*/)
{
    const auto side = [&file](std::size_t at) {
        std::uint32_t v = 0;
        for (std::size_t i = 0; i < 4; ++i)
        {
            v = (v << 8U) | std::to_integer<std::uint32_t>(file[at + i]);
        }
        return v;
    };
    if (file.size() < 33)
    {
        return fail(ErrorCode::InvalidData, "not a picture");
    }
    model::Bitmap bitmap{side(16), side(20), {}};
    const std::uint64_t pixels = std::uint64_t{bitmap.width} * bitmap.height;
    if ((file.size() - 33) / 4 < pixels)
    {
        return fail(ErrorCode::InvalidData, "a picture cut short");
    }
    bitmap.bgra.resize(static_cast<std::size_t>(pixels));
    for (std::size_t i = 0; i < bitmap.bgra.size(); ++i)
    {
        std::memcpy(&bitmap.bgra[i], file.data() + 33 + (i * 4), 4);
    }
    return bitmap;
}

// No clips: it moves in our way.
inline GlbWriter rocket()
{
    GlbWriter glb;
    const auto cream = glb.material({0.90F, 0.86F, 0.76F});
    const auto red = glb.material({0.80F, 0.10F, 0.09F});
    const auto blue = glb.material({0.10F, 0.42F, 0.72F});
    const auto dark = glb.material({0.06F, 0.06F, 0.10F});
    Surface body;
    Surface nose;
    std::vector<std::array<float, 2>> low;
    std::vector<std::array<float, 2>> high;
    for (int i = 0; i <= 24; ++i)
    {
        const float t = static_cast<float>(i) / 24.0F;
        const auto wide = [](float y) {
            return 0.62F * std::sqrt(std::max(0.0F, 1.0F - std::pow(std::abs((y - 0.95F) / 1.55F), 2.3F)));
        };
        low.push_back({wide(0.30F + (t * 1.25F)), 0.30F + (t * 1.25F)});
        high.push_back({wide(1.55F + (t * 0.95F)), 1.55F + (t * 0.95F)});
    }
    low.insert(low.begin(), {0.0F, 0.30F});
    body.turned(low);
    nose.turned(high);
    nose.turned({{0.0F, 1.52F}, {0.60F, 1.50F}, {0.63F, 1.53F}, {0.60F, 1.57F}, {0.55F, 1.58F}});
    Surface fins;
    for (int i = 0; i < 4; ++i)
    {
        const float around = 1.5707963F * (static_cast<float>(i) + 0.5F);
        Surface fin;
        fin.block({0.0F, 0.0F, 0.0F}, {0.30F, 0.42F, 0.07F}, 0.6F);
        for (std::size_t v = 0; v < fin.count(); ++v)
        {
            float* p = &fin.at[v * 3];
            const float x = p[0] + 0.66F;
            const float y = p[1] + 0.42F - ((x - 0.4F) * 0.28F) + 0.16F;
            const float z = p[2];
            float* n = &fin.normal[v * 3];
            const Point m{n[0], n[1], n[2]};
            p[0] = (x * std::cos(around)) + (z * std::sin(around));
            p[1] = y;
            p[2] = (z * std::cos(around)) - (x * std::sin(around));
            n[0] = (m[0] * std::cos(around)) + (m[2] * std::sin(around));
            n[2] = (m[2] * std::cos(around)) - (m[0] * std::sin(around));
        }
        const auto from = static_cast<std::uint32_t>(fins.count());
        fins.at.insert(fins.at.end(), fin.at.begin(), fin.at.end());
        fins.normal.insert(fins.normal.end(), fin.normal.begin(), fin.normal.end());
        for (const std::uint32_t k : fin.order)
        {
            fins.order.push_back(from + k);
        }
    }
    Surface ring;
    ring.block({0.0F, 1.08F, 0.56F}, {0.30F, 0.30F, 0.10F}, 1.0F);
    Surface glass;
    glass.block({0.0F, 1.08F, 0.60F}, {0.215F, 0.215F, 0.10F}, 1.0F);
    Surface nozzle;
    nozzle.turned({{0.0F, 0.12F}, {0.34F, 0.12F}, {0.27F, 0.36F}});
    glb.json["meshes"].push_back({{"primitives",
                                   {body.to(glb, cream), nose.to(glb, red), fins.to(glb, red),
                                    ring.to(glb, cream), glass.to(glb, blue), nozzle.to(glb, dark)}}});
    glb.node({{"name", "Rocket"}, {"mesh", 0}});
    return glb;
}

// A sheet folded: no normals, a picture on it, seen from both sides.
inline GlbWriter boat()
{
    GlbWriter glb;
    const auto paper = glb.material({1.0F, 1.0F, 1.0F}, true);
    const auto file = picture(128, 128, [](std::uint32_t x, std::uint32_t y) {
        return y % 16 < 2 ? 0xFF9CC4E8U : (x % 64) < 2 ? 0xFFE58A98U : 0xFFFBF6E8U;
    });
    glb.json["images"] = {{{"mimeType", "image/png"}, {"bufferView", glb.view(file.data(), file.size())}}};
    glb.json["textures"] = {{{"source", 0}}};
    glb.json["materials"][paper]["pbrMetallicRoughness"]["baseColorTexture"] = {{"index", 0}};
    Surface sheet;
    const auto fold = [&sheet](Point a, Point b, Point c) {
        for (const Point& p : {a, b, c})
        {
            sheet.order.push_back(static_cast<std::uint32_t>(sheet.count()));
            sheet.at.insert(sheet.at.end(), p.begin(), p.end());
            sheet.uv.insert(sheet.uv.end(), {p[2] * 0.5F, p[1]});
        }
    };
    const Point bow{0.0F, 0.72F, 1.25F};
    const Point stern{0.0F, 0.72F, -1.25F};
    const Point keelFront{0.0F, 0.0F, 0.62F};
    const Point keelBack{0.0F, 0.0F, -0.62F};
    const Point peak{0.0F, 1.45F, 0.0F};
    for (const float side : {-1.0F, 1.0F})
    {
        const Point edge{side * 0.58F, 0.52F, 0.0F};
        const Point foot{side * 0.24F, 0.0F, 0.0F};
        fold(bow, keelFront, edge);
        fold(keelFront, foot, edge);
        fold(foot, keelBack, edge);
        fold(keelBack, stern, edge);
        fold(keelFront, keelBack, foot);
        fold(peak, {side * 0.30F, 0.40F, 0.0F}, {0.0F, 0.40F, 0.74F});
        fold(peak, {side * 0.30F, 0.40F, 0.0F}, {0.0F, 0.40F, -0.74F});
    }
    glb.json["meshes"].push_back({{"primitives", {sheet.to(glb, paper)}}});
    glb.node({{"name", "Paper boat"}, {"mesh", 0}});
    return glb;
}

// A skeleton, one skin, and clips named as programs name them.
inline GlbWriter robot(std::size_t fine = 24)
{
    GlbWriter glb;
    enum : int
    {
        kHips,
        kHead,
        kArmLeft,
        kArmRight,
        kLegLeft,
        kLegRight,
        kShinLeft,
        kShinRight,
        kBones,
    };
    const std::array<Point, kBones> places = {{{0.0F, 0.62F, 0.0F},
                                               {0.0F, 1.22F, 0.0F},
                                               {0.44F, 1.06F, 0.0F},
                                               {-0.44F, 1.06F, 0.0F},
                                               {0.20F, 0.58F, 0.0F},
                                               {-0.20F, 0.58F, 0.0F},
                                               {0.20F, 0.32F, 0.0F},
                                               {-0.20F, 0.32F, 0.0F}}};
    const std::array<int, kBones> parents = {-1, kHips, kHips, kHips, kHips, kHips, kLegLeft, kLegRight};
    const std::array<const char*, kBones> names = {"Hips",  "Head",  "Arm.L",  "Arm.R",
                                                   "Leg.L", "Leg.R", "Shin.L", "Shin.R"};

    const auto teal = glb.material({0.10F, 0.50F, 0.48F});
    const auto sand = glb.material({0.88F, 0.78F, 0.58F});
    const auto dark = glb.material({0.03F, 0.05F, 0.09F});
    const auto light = glb.material({0.45F, 0.95F, 0.80F});
    glb.json["materials"][light]["extensions"] = {{"KHR_materials_unlit", Json::object()}};
    glb.json["extensionsUsed"] = {"KHR_materials_unlit"};
    Surface shell;
    shell.block({0.0F, 0.86F, 0.0F}, {0.38F, 0.32F, 0.29F}, 0.55F, kHips, fine);
    shell.block({0.0F, 1.58F, 0.0F}, {0.52F, 0.38F, 0.42F}, 0.50F, kHead, fine);
    Surface joints;
    for (const int side : {0, 1})
    {
        const float s = side == 0 ? 1.0F : -1.0F;
        joints.block({s * 0.50F, 0.86F, 0.0F}, {0.095F, 0.24F, 0.11F}, 0.8F, kArmLeft + side, fine);
        shell.block({s * 0.51F, 0.60F, 0.02F}, {0.13F, 0.13F, 0.13F}, 1.0F, kArmLeft + side, fine);
        joints.block({s * 0.20F, 0.45F, 0.0F}, {0.11F, 0.18F, 0.11F}, 0.8F, kLegLeft + side, fine);
        joints.block({s * 0.20F, 0.24F, 0.0F}, {0.10F, 0.15F, 0.10F}, 0.8F, kShinLeft + side, fine);
        shell.block({s * 0.20F, 0.09F, 0.06F}, {0.16F, 0.09F, 0.23F}, 0.6F, kShinLeft + side, fine);
        shell.block({s * 0.55F, 1.58F, 0.0F}, {0.07F, 0.14F, 0.14F}, 0.7F, kHead, fine);
    }
    joints.block({0.0F, 2.05F, 0.0F}, {0.025F, 0.13F, 0.025F}, 0.8F, kHead, fine);
    Surface screen;
    screen.block({0.0F, 1.57F, 0.36F}, {0.40F, 0.26F, 0.10F}, 0.45F, kHead, fine);
    Surface eyes;
    for (const float s : {-1.0F, 1.0F})
    {
        eyes.block({s * 0.17F, 1.60F, 0.455F}, {0.065F, 0.095F, 0.03F}, 1.0F, kHead, fine);
    }
    eyes.block({0.0F, 2.21F, 0.0F}, {0.075F, 0.075F, 0.075F}, 1.0F, kHead, fine);
    glb.json["meshes"].push_back(
        {{"primitives",
          {shell.to(glb, teal), joints.to(glb, sand), screen.to(glb, dark), eyes.to(glb, light)}}});

    std::vector<float> back;
    Json bones = Json::array();
    for (std::size_t b = 0; b < kBones; ++b)
    {
        const Point& p = places[b];
        back.insert(back.end(), {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -p[0], -p[1], -p[2], 1});
        Point from = p;
        if (parents[b] >= 0)
        {
            const Point& q = places[static_cast<std::size_t>(parents[b])];
            from = {p[0] - q[0], p[1] - q[1], p[2] - q[2]};
        }
        Json bone = {{"name", names[b]}, {"translation", from}};
        for (std::size_t c = 0; c < kBones; ++c)
        {
            if (parents[c] == static_cast<int>(b))
            {
                bone["children"].push_back(c);
            }
        }
        glb.node(std::move(bone), parents[b] < 0);
        bones.push_back(b);
    }
    glb.json["skins"] = {{{"joints", bones}, {"inverseBindMatrices", glb.floats(back, "MAT4", 16)}}};
    glb.node({{"name", "Robot"}, {"mesh", 0}, {"skin", 0}});

    const auto clip = [&glb](const char* name, float seconds, int keys,
                             const std::vector<std::pair<int, std::function<Quat(float)>>>& turns,
                             const std::function<Point(float)>& hips) {
        std::vector<float> times;
        for (int k = 0; k <= keys; ++k)
        {
            times.push_back(seconds * static_cast<float>(k) / static_cast<float>(keys));
        }
        const std::size_t when = glb.floats(times, "SCALAR", 1);
        Json one = {{"name", name}, {"channels", Json::array()}, {"samplers", Json::array()}};
        const auto add = [&](int node, const char* path, std::size_t values) {
            one["channels"].push_back(
                {{"sampler", one["samplers"].size()}, {"target", {{"node", node}, {"path", path}}}});
            one["samplers"].push_back({{"input", when}, {"output", values}});
        };
        for (const auto& [node, turn] : turns)
        {
            std::vector<float> values;
            for (const float time : times)
            {
                const Quat q = turn(time / seconds);
                values.insert(values.end(), q.begin(), q.end());
            }
            add(node, "rotation", glb.floats(values, "VEC4", 4));
        }
        std::vector<float> values;
        for (const float time : times)
        {
            const Point p = hips(time / seconds);
            values.insert(values.end(), p.begin(), p.end());
        }
        add(kHips, "translation", glb.floats(values, "VEC3", 3));
        glb.json["animations"].push_back(std::move(one));
    };
    const auto forward = [](float angle) {
        return Quat{std::sin(angle * 0.5F), 0.0F, 0.0F, std::cos(angle * 0.5F)};
    };
    const auto aside = [](float angle) {
        return Quat{0.0F, 0.0F, std::sin(angle * 0.5F), std::cos(angle * 0.5F)};
    };
    const auto wave = [](float t, float late = 0.0F) { return std::sin(6.2831853F * (t + late)); };
    clip("Armature|Idle", 2.0F, 24,
         {{kArmLeft, [=](float t) { return aside(0.12F + (0.05F * wave(t))); }},
          {kArmRight, [=](float t) { return aside(-0.12F - (0.05F * wave(t))); }}},
         [=](float t) { return Point{0.0F, 0.62F + (0.012F * wave(t)), 0.0F}; });
    // (It goes forward, as many do: it is drawn where it is.)
    const auto steps = [&](const char* name, float seconds, float swing, float goes) {
        clip(name, seconds, 24,
             {{kLegLeft, [=](float t) { return forward(-swing * wave(t)); }},
              {kLegRight, [=](float t) { return forward(swing * wave(t)); }},
              {kShinLeft, [=](float t) { return forward(swing * std::max(0.0F, wave(t, 0.25F)) * 1.3F); }},
              {kShinRight, [=](float t) { return forward(swing * std::max(0.0F, wave(t, 0.75F)) * 1.3F); }},
              {kArmLeft, [=](float t) { return forward(swing * 0.9F * wave(t)); }},
              {kArmRight, [=](float t) { return forward(-swing * 0.9F * wave(t)); }}},
             [=](float t) { return Point{0.0F, 0.60F + (0.03F * wave(t * 2.0F)), goes * t}; });
    };
    steps("Armature|Walk_Cycle", 0.9F, 0.55F, 1.4F);
    steps("Armature|CORRENDO", 0.6F, 0.95F, 2.4F);
    clip("Armature|Pulo", 0.6F, 24,
         {{kArmLeft, [=](float t) { return aside(2.4F * std::sin(3.14159265F * t)); }},
          {kArmRight, [=](float t) { return aside(-2.4F * std::sin(3.14159265F * t)); }},
          {kLegLeft, [=](float t) { return forward(-0.7F * std::sin(3.14159265F * t)); }},
          {kLegRight, [=](float t) { return forward(-0.3F * std::sin(3.14159265F * t)); }}},
         [=](float t) { return Point{0.0F, 0.62F + (0.25F * std::sin(3.14159265F * t)), 0.0F}; });
    glb.json["asset"]["extras"] = {{"title", "Little robot"}};
    return glb;
}

} // namespace rmw::test
