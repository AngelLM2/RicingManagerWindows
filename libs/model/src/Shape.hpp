#pragma once

#include "rmw/model/Model.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

// A model once read, and the little arithmetic it needs. Every index in it was checked when it was made
// (Build.cpp).
namespace rmw::model
{

struct V2
{
    float x = 0.0F;
    float y = 0.0F;
};
struct V3
{
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
};
constexpr V3 operator+(V3 a, V3 b) noexcept
{
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
constexpr V3 operator-(V3 a, V3 b) noexcept
{
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
constexpr V3 operator*(V3 a, float s) noexcept
{
    return {a.x * s, a.y * s, a.z * s};
}
constexpr V3 operator*(V3 a, V3 b) noexcept
{
    return {a.x * b.x, a.y * b.y, a.z * b.z};
}
constexpr float dot(V3 a, V3 b) noexcept
{
    return (a.x * b.x) + (a.y * b.y) + (a.z * b.z);
}
constexpr V3 cross(V3 a, V3 b) noexcept
{
    return {(a.y * b.z) - (a.z * b.y), (a.z * b.x) - (a.x * b.z), (a.x * b.y) - (a.y * b.x)};
}
constexpr float mix(float a, float b, float t) noexcept
{
    return a + ((b - a) * t);
}
constexpr V3 mix(V3 a, V3 b, float t) noexcept
{
    return a + ((b - a) * t);
}
constexpr float smooth(float from, float to, float x) noexcept
{
    const float t = std::clamp((x - from) / (to - from), 0.0F, 1.0F);
    return t * t * (3.0F - (2.0F * t));
}
inline bool finite(V3 v) noexcept
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

struct Turn // a quaternion
{
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float w = 1.0F;
};

// Where three directions and the origin go.
struct Matrix
{
    V3 x{1.0F, 0.0F, 0.0F};
    V3 y{0.0F, 1.0F, 0.0F};
    V3 z{0.0F, 0.0F, 1.0F};
    V3 at;

    [[nodiscard]] constexpr V3 way(V3 v) const noexcept { return x * v.x + y * v.y + z * v.z; }
    [[nodiscard]] constexpr V3 place(V3 v) const noexcept { return way(v) + at; }
};
constexpr Matrix operator*(const Matrix& a, const Matrix& b) noexcept
{
    return {a.way(b.x), a.way(b.y), a.way(b.z), a.place(b.at)};
}

struct Stand // of a node, before its parent's
{
    V3 at;
    Turn turn;
    V3 size{1.0F, 1.0F, 1.0F};
};
[[nodiscard]] inline Matrix matrixOf(const Stand& s) noexcept
{
    const Turn& q = s.turn;
    return {V3{1.0F - (2.0F * ((q.y * q.y) + (q.z * q.z))), 2.0F * ((q.x * q.y) + (q.w * q.z)),
               2.0F * ((q.x * q.z) - (q.w * q.y))} *
                s.size.x,
            V3{2.0F * ((q.x * q.y) - (q.w * q.z)), 1.0F - (2.0F * ((q.x * q.x) + (q.z * q.z))),
               2.0F * ((q.y * q.z) + (q.w * q.x))} *
                s.size.y,
            V3{2.0F * ((q.x * q.z) + (q.w * q.y)), 2.0F * ((q.y * q.z) - (q.w * q.x)),
               1.0F - (2.0F * ((q.x * q.x) + (q.y * q.y)))} *
                s.size.z,
            s.at};
}

// A parent always comes before its children.
struct Node
{
    int parent = -1;
    Stand stand;
    std::optional<Matrix> fixed; // instead of `stand`: it cannot be moved by a clip
};

enum class Cover : std::uint8_t
{
    Solid,
    Mask, // there or not
    Veil, // seen through
};
enum class Wrap : std::uint8_t
{
    Repeat,
    Clamp,
    Mirror,
};

// Colors are kept squared, as in BuddyArt.cpp: light adds up as it does.
struct Material
{
    V3 color{1.0F, 1.0F, 1.0F};
    float alpha = 1.0F;
    V3 glow;
    int texture = -1; // of Shape::textures
    Wrap across = Wrap::Repeat;
    Wrap down = Wrap::Repeat;
    Cover cover = Cover::Solid;
    float cutoff = 0.5F;
    bool twoSided = false;
    bool unlit = false;
};

// Each half as large as the one before, in one block.
struct Texture
{
    struct Level
    {
        std::size_t from = 0;
        int width = 1;
        int height = 1;
    };
    std::vector<Level> levels;
    std::vector<std::uint32_t> bgra;
};

struct Skin
{
    std::vector<int> joints;  // nodes
    std::vector<Matrix> back; // from the rest of each
};

// Triangles in a row, of one material, moved by one node or by one skin.
struct Piece
{
    std::uint32_t firstTriangle = 0;
    std::uint32_t triangles = 0;
    std::uint32_t firstVertex = 0;
    std::uint32_t vertices = 0;
    int node = 0;
    int skin = -1;
    int material = 0;
    bool faceted = false; // it came with no normals: every triangle is flat
};

enum class Path : std::uint8_t
{
    At,
    Turn,
    Size,
};
enum class Between : std::uint8_t
{
    Linear,
    Step,
    Cubic,
};
struct Channel
{
    int node = 0;
    Path path = Path::At;
    Between between = Between::Linear;
    std::vector<float> times;  // rising
    std::vector<float> values; // 3 or 4 of each; three times that when Cubic: in, value, out
};
struct Clip
{
    float length = 0.0F;
    std::vector<Channel> channels;
    V3 shift; // puts it on the ground and in the middle
};

struct Shape
{
    std::vector<Node> nodes;
    std::vector<Skin> skins;
    std::vector<Material> materials;
    std::vector<Texture> textures;
    std::vector<Piece> pieces;
    std::vector<std::array<std::uint32_t, 3>> triangles;
    // Of each vertex; the ones nothing needs are empty.
    std::vector<V3> at;
    std::vector<V3> normal;
    std::vector<V2> uv;
    std::vector<std::array<float, 4>> color;
    std::vector<std::array<std::uint16_t, 4>> joints;
    std::vector<std::array<float, 4>> weights;

    std::array<std::optional<Clip>, kActions> clips;
    int head = -1; // the node that looks around, when there is one and only one so named

    // As it stands: what it takes from the model's own measures to units.
    V3 middle; // between its feet
    float unit = 1.0F;
    V3 half; // of its box, in units
    std::vector<V3>
        outmost; // enough of its outermost points, in units from its feet, to know how low it goes

    About about;
};

// Move.cpp
// ------------------------------------------------------------------------------------------------------

// Where every node is. `blend` between two clips; either may be null (the rest pose).
struct Moving
{
    const Clip* now = nullptr;
    float at = 0.0F;
    const Clip* before = nullptr;
    float beforeAt = 0.0F;
    float blend = 1.0F;
    float headYaw = 0.0F;
    float headPitch = 0.0F;
};
struct Joints // kept from one frame to the next
{
    std::vector<Stand> stands;
    std::vector<Stand> others;
    std::vector<Matrix> nodes;
};
void pose(const Shape& shape, const Moving& moving, Joints& into);
// From the model's own measures, where it stands, to what we see of it: x right, y up, z to us, in units.
[[nodiscard]] Matrix seenAs(const Shape& shape, const State& state, const Fit& fit);
[[nodiscard]] Moving movingOf(const Shape& shape, const State& state);

// Words.cpp: whether a node is the head, by its name.
[[nodiscard]] bool namesHead(std::string_view node);

// Life.cpp: what plays for an action, when it has no clip of its own; null: nothing does.
[[nodiscard]] const Clip* clipFor(const Shape& shape, Action action) noexcept;

} // namespace rmw::model
