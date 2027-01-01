#include "Shape.hpp"

#include <bit>
#include <utility>

// How a model is drawn. Each pixel has sixteen places; the triangle that is closest to us at each of them is
// found first, and only then, once to a pixel, the color of each triangle seen in it. So a surface costs what
// is seen of it, and its edges are smooth. Then the white line around it and its shadow, as BuddyArt.cpp
// draws them.
namespace rmw::model
{
namespace
{

using bar::buddy::kFeetX;
using bar::buddy::kFeetY;
using bar::buddy::kTall;
using bar::buddy::kWide;

constexpr int kFine = 4;         // places across a pixel, and down
constexpr int kPlace = 16;       // the corners of a triangle fall on sixteenths of a place
constexpr float kEye = 560.0F;   // how far from it we are, units: what is closer is a little larger
constexpr float kEyeUp = 30.0F;  // and at what height
constexpr float kOutline = 2.6F; // units

V3 normal(V3 a) noexcept
{
    const float length = std::sqrt(dot(a, a));
    return length > 1e-12F ? a * (1.0F / length) : V3{0.0F, 0.0F, 1.0F};
}

const V3 kLight = normal({-0.42F, 0.76F, 0.50F});

constexpr V3 tone(std::uint32_t hex) noexcept
{
    const auto part = [](std::uint32_t c) {
        const float v = static_cast<float>(c & 0xFFU) / 255.0F;
        return v * v;
    };
    return {part(hex >> 16U), part(hex >> 8U), part(hex)};
}

// The light of the others (Canvas::lit), so that they belong together.
V3 lit(V3 n, V3 color) noexcept
{
    const float facing = (dot(n, kLight) * 0.5F) + 0.5F;
    const float light = smooth(0.16F, 0.60F, facing);
    const V3 dim{color.x * 0.66F, color.y * 0.61F, color.z * 0.72F};
    const V3 out = mix(dim, color, light);
    const float dark = 1.0F - std::min(1.0F, (color.x + color.y + color.z) * 1.6F);
    const float above = smooth(0.70F, 1.0F, facing);
    return out + (color * 0.10F + V3{0.030F, 0.029F, 0.034F} * (1.0F + (1.4F * dark))) * above;
}

struct Corner // where a vertex is seen, in places; `near` is larger the closer it is
{
    float x = 0.0F;
    float y = 0.0F;
    float near = 0.0F; // 0: not to be drawn
};

struct Move // of a joint, and of the normals it turns
{
    Matrix m;
    V3 nx;
    V3 ny;
    V3 nz;
};
Move moveOf(const Matrix& m) noexcept
{
    const V3 a = cross(m.y, m.z);
    const float side = dot(m.x, a) < 0.0F ? -1.0F : 1.0F;
    return {m, a * side, cross(m.z, m.x) * side, cross(m.x, m.y) * side};
}

struct Pixel // color times how much of it there is
{
    V3 color;
    float seen = 0.0F;

    void over(V3 with, float much) noexcept
    {
        color = color * (1.0F - much) + with * much;
        seen = (seen * (1.0F - much)) + much;
    }
};

float along(float v, Wrap wrap) noexcept
{
    switch (wrap)
    {
    case Wrap::Clamp:
        return std::clamp(v, 0.0F, 1.0F);
    case Wrap::Mirror: {
        const float two = v - (2.0F * std::floor(v * 0.5F));
        return two > 1.0F ? 2.0F - two : two;
    }
    case Wrap::Repeat:
        break;
    }
    return v - std::floor(v);
}

struct Sample
{
    V3 color;
    float alpha = 1.0F;
};
// `ratio`: how many points of the picture, in area, fall in one pixel.
Sample sample(const Texture& texture, const Material& material, V2 uv, float ratio) noexcept
{
    // (Half the exponent: the logarithm in base two of its side.)
    const int exponent =
        static_cast<int>(std::bit_cast<std::uint32_t>(std::clamp(ratio * 1.6F, 1.0F, 1e12F)) >> 23U) - 127;
    const auto which =
        std::min(static_cast<std::size_t>(std::max(exponent, 0)) / 2, texture.levels.size() - 1);
    const Texture::Level& level = texture.levels[which];
    const float x = (along(uv.x, material.across) * static_cast<float>(level.width)) - 0.5F;
    const float y = (along(uv.y, material.down) * static_cast<float>(level.height)) - 0.5F;
    const float fx = std::floor(x);
    const float fy = std::floor(y);
    const auto wrapped = [](int at, int size, Wrap wrap) {
        if (wrap == Wrap::Repeat)
        {
            return at < 0 ? at + size : at >= size ? at - size : at;
        }
        return std::clamp(at, 0, size - 1);
    };
    const int x0 = wrapped(static_cast<int>(fx), level.width, material.across);
    const int x1 = wrapped(static_cast<int>(fx) + 1, level.width, material.across);
    const int y0 = wrapped(static_cast<int>(fy), level.height, material.down);
    const int y1 = wrapped(static_cast<int>(fy) + 1, level.height, material.down);
    const std::uint32_t* texels = texture.bgra.data() + level.from;
    const auto at = [&](int px, int py) {
        return texels[(static_cast<std::size_t>(py) * static_cast<std::size_t>(level.width)) +
                      static_cast<std::size_t>(px)];
    };
    const std::array<std::uint32_t, 4> four = {at(x0, y0), at(x1, y0), at(x0, y1), at(x1, y1)};
    const float tx = x - fx;
    const float ty = y - fy;
    const std::array<float, 4> much = {(1.0F - tx) * (1.0F - ty), tx * (1.0F - ty), (1.0F - tx) * ty,
                                       tx * ty};
    V3 color;
    float alpha = 0.0F;
    for (std::size_t i = 0; i < 4; ++i)
    {
        const std::uint32_t c = four[i];
        color = color + V3{static_cast<float>((c >> 16U) & 0xFFU), static_cast<float>((c >> 8U) & 0xFFU),
                           static_cast<float>(c & 0xFFU)} *
                            much[i];
        alpha += static_cast<float>(c >> 24U) * much[i];
    }
    color = color * (1.0F / 255.0F);
    return {color * color, alpha / 255.0F};
}

} // namespace

struct Painter::Memory
{
    Joints joints;
    std::vector<Move> moves;
    std::vector<Corner> corners;
    std::vector<V3> normals;
    std::vector<bool> mirrored; // of each piece
    // Of each place.
    std::vector<float> near;
    std::vector<std::uint32_t> which; // triangle + 1
    // Of each pixel.
    std::vector<Pixel> pixels;
    std::vector<V3> colors;   // the model's own there
    std::vector<float> deep;  // how close to us it is there, units
    std::vector<float> there; // how much of it the model covers
    std::vector<float> apart; // from the model's edge, pixels

    const Shape* shape = nullptr;
    float scale = 1.0F;
    int width = 0;
    int height = 0;
    int left = 0; // what it covers, pixels; empty: right <= left
    int top = 0;
    int right = 0;
    int bottom = 0;

    void begin(int toWidth, int toHeight);
    void bend(const Matrix& seen);
    void piece(std::size_t index);
    void triangle(const Material& material, std::uint32_t index, bool mirror);
    [[nodiscard]] V3 weigh(const std::array<std::uint32_t, 3>& t, float x, float y) const noexcept;
    [[nodiscard]] float ratio(const std::array<std::uint32_t, 3>& t, const Material& material) const noexcept;
    [[nodiscard]] Sample own(const std::array<std::uint32_t, 3>& t, const Material& material,
                             V3 weights) const noexcept;
    [[nodiscard]] V3 shade(const Piece& piece, bool mirror, std::uint32_t index, float x,
                           float y) const noexcept;
    void color();
    void folds();
    void line();
    void shadow(float lift);
    void into(bar::buddy::Picture& picture);
};

void Painter::Memory::begin(int toWidth, int toHeight)
{
    width = toWidth;
    height = toHeight;
    const auto pixelCount = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    near.assign(pixelCount * kFine * kFine, 0.0F);
    which.resize(near.size());
    pixels.assign(pixelCount, {});
    colors.resize(pixelCount);
    deep.resize(pixelCount);
    there.assign(pixelCount, 0.0F);
    apart.assign(pixelCount, 1e9F);
    left = width * kFine;
    top = height * kFine;
    right = 0;
    bottom = 0;
}

void Painter::Memory::bend(const Matrix& seen)
{
    const Shape& s = *shape;
    corners.resize(s.at.size());
    normals.resize(s.at.size());
    mirrored.assign(s.pieces.size(), false);
    const float fine = scale * static_cast<float>(kFine);
    const auto put = [&](std::size_t v, V3 place, V3 way) {
        normals[v] = way;
        const float away = (kEye - place.z) * (1.0F / kEye);
        const float closer = 1.0F / away;
        const float x = (kFeetX + (place.x * closer)) * fine;
        const float y = (kFeetY - kEyeUp - ((place.y - kEyeUp) * closer)) * fine;
        // (Written so that what is not a number is out too.)
        const bool good = away > 0.3F && away < 4.0F && std::abs(x) < 30'000.0F && std::abs(y) < 30'000.0F;
        corners[v] = good ? Corner{x, y, closer} : Corner{};
    };
    const V3* at = s.at.data();
    const V3* normalAt = s.normal.data();
    int lastSkin = -1;
    for (std::size_t p = 0; p < s.pieces.size(); ++p)
    {
        const Piece& piece = s.pieces[p];
        const std::size_t from = piece.firstVertex;
        const std::size_t to = from + piece.vertices;
        if (piece.skin < 0)
        {
            const Move m = moveOf(seen * joints.nodes[static_cast<std::size_t>(piece.node)]);
            mirrored[p] = dot(m.m.x, cross(m.m.y, m.m.z)) < 0.0F;
            for (std::size_t v = from; v < to; ++v)
            {
                const V3 n = normalAt[v];
                put(v, m.m.place(at[v]), m.nx * n.x + m.ny * n.y + m.nz * n.z);
            }
            continue;
        }
        if (piece.skin != lastSkin)
        {
            lastSkin = piece.skin;
            const Skin& skin = s.skins[static_cast<std::size_t>(piece.skin)];
            moves.resize(skin.joints.size());
            for (std::size_t j = 0; j < moves.size(); ++j)
            {
                moves[j] =
                    moveOf(seen * (joints.nodes[static_cast<std::size_t>(skin.joints[j])] * skin.back[j]));
            }
        }
        const Matrix& first = moves[0].m;
        mirrored[p] = dot(first.x, cross(first.y, first.z)) < 0.0F;
        const Move* bones = moves.data();
        for (std::size_t v = from; v < to; ++v)
        {
            const V3 a = at[v];
            const V3 n = normalAt[v];
            V3 place;
            V3 way;
            for (std::size_t k = 0; k < 4; ++k)
            {
                const float weight = s.weights[v][k];
                if (weight > 0.0F)
                {
                    const Move& m = bones[s.joints[v][k]];
                    place = place + m.m.place(a) * weight;
                    way = way + (m.nx * n.x + m.ny * n.y + m.nz * n.z) * weight;
                }
            }
            put(v, place, way);
        }
    }
}

// How much of each corner there is at a place, as it really is and not as it is seen.
V3 Painter::Memory::weigh(const std::array<std::uint32_t, 3>& t, float x, float y) const noexcept
{
    const Corner& a = corners[t[0]];
    const Corner& b = corners[t[1]];
    const Corner& c = corners[t[2]];
    const float area = ((b.x - a.x) * (c.y - a.y)) - ((c.x - a.x) * (b.y - a.y));
    const float one = std::abs(area) > 1e-9F ? 1.0F / area : 0.0F;
    const float wb = std::clamp((((x - a.x) * (c.y - a.y)) - ((c.x - a.x) * (y - a.y))) * one, 0.0F, 1.0F);
    const float wc =
        std::clamp((((b.x - a.x) * (y - a.y)) - ((x - a.x) * (b.y - a.y))) * one, 0.0F, 1.0F - wb);
    const V3 w{(1.0F - wb - wc) * a.near, wb * b.near, wc * c.near};
    return w * (1.0F / (w.x + w.y + w.z));
}

float Painter::Memory::ratio(const std::array<std::uint32_t, 3>& t, const Material& material) const noexcept
{
    const Shape& s = *shape;
    const Texture::Level& level = s.textures[static_cast<std::size_t>(material.texture)].levels.front();
    const auto across = [](float ax, float ay, float bx, float by) {
        return std::abs((ax * by) - (ay * bx));
    };
    const Corner& a = corners[t[0]];
    const Corner& b = corners[t[1]];
    const Corner& c = corners[t[2]];
    const V2 ua = s.uv[t[0]];
    const V2 ub = s.uv[t[1]];
    const V2 uc = s.uv[t[2]];
    const float seen = across(b.x - a.x, b.y - a.y, c.x - a.x, c.y - a.y) * (1.0F / (kFine * kFine));
    const float texels = across(ub.x - ua.x, ub.y - ua.y, uc.x - ua.x, uc.y - ua.y) *
                         static_cast<float>(level.width) * static_cast<float>(level.height);
    return std::min(texels, 1e12F) / std::max(seen, 1e-4F);
}

// Its own color there, before any light.
Sample Painter::Memory::own(const std::array<std::uint32_t, 3>& t, const Material& material,
                            V3 w) const noexcept
{
    const Shape& s = *shape;
    Sample out{material.color, material.alpha};
    if (material.texture >= 0)
    {
        const V2 ua = s.uv[t[0]];
        const V2 ub = s.uv[t[1]];
        const V2 uc = s.uv[t[2]];
        const V2 uv{(ua.x * w.x) + (ub.x * w.y) + (uc.x * w.z), (ua.y * w.x) + (ub.y * w.y) + (uc.y * w.z)};
        const Sample seen =
            sample(s.textures[static_cast<std::size_t>(material.texture)], material, uv, ratio(t, material));
        out.color = out.color * seen.color;
        out.alpha *= seen.alpha;
    }
    if (!s.color.empty())
    {
        const auto& a = s.color[t[0]];
        const auto& b = s.color[t[1]];
        const auto& c = s.color[t[2]];
        const auto part = [&](std::size_t i) { return (a[i] * w.x) + (b[i] * w.y) + (c[i] * w.z); };
        out.color = out.color * V3{part(0), part(1), part(2)};
        out.alpha *= part(3);
    }
    return out;
}

void Painter::Memory::triangle(const Material& material, std::uint32_t index, bool mirror)
{
    const auto& t = shape->triangles[index];
    const Corner* a = &corners[t[0]];
    const Corner* b = &corners[t[1]];
    const Corner* c = &corners[t[2]];
    if (a->near <= 0.0F || b->near <= 0.0F || c->near <= 0.0F)
    {
        return;
    }
    const auto fixed = [](float v) { return static_cast<std::int64_t>(std::floor((v * kPlace) + 0.5F)); };
    std::int64_t ax = fixed(a->x);
    std::int64_t ay = fixed(a->y);
    std::int64_t bx = fixed(b->x);
    std::int64_t by = fixed(b->y);
    std::int64_t cx = fixed(c->x);
    std::int64_t cy = fixed(c->y);
    std::int64_t area = ((bx - ax) * (cy - ay)) - ((cx - ax) * (by - ay));
    // (Down is positive here: what faces us goes the other way around.)
    if (area == 0 || (!material.twoSided && (area < 0) == mirror))
    {
        return;
    }
    if (area < 0)
    {
        std::swap(b, c);
        std::swap(bx, cx);
        std::swap(by, cy);
        area = -area;
    }
    constexpr std::int64_t kHalf = kPlace / 2;
    const auto first = [](std::int64_t v) { return static_cast<int>((v + kHalf - 1) >> 4); };
    const auto last = [](std::int64_t v) { return static_cast<int>((v - kHalf) >> 4); };
    static_assert(kPlace == 16);
    const int x0 = std::max(first(std::min({ax, bx, cx})), 0);
    const int x1 = std::min(last(std::max({ax, bx, cx})), (width * kFine) - 1);
    const int y0 = std::max(first(std::min({ay, by, cy})), 0);
    const int y1 = std::min(last(std::max({ay, by, cy})), (height * kFine) - 1);
    if (x0 > x1 || y0 > y1)
    {
        return;
    }
    // On which side of each of its edges a place is; on the edge itself it belongs to one of the two that
    // share it.
    struct Edge
    {
        std::int64_t at;
        std::int64_t right;
        std::int64_t down;
    };
    const std::int64_t px = (std::int64_t{x0} * kPlace) + kHalf;
    const std::int64_t py = (std::int64_t{y0} * kPlace) + kHalf;
    const auto edge = [px, py](std::int64_t fx, std::int64_t fy, std::int64_t tx, std::int64_t ty) -> Edge {
        const bool keeps = ty < fy || (ty == fy && tx > fx);
        return {((tx - fx) * (py - fy)) - ((ty - fy) * (px - fx)) - (keeps ? 0 : 1), (fy - ty) * kPlace,
                (tx - fx) * kPlace};
    };
    Edge ea = edge(bx, by, cx, cy);
    Edge eb = edge(cx, cy, ax, ay);
    Edge ec = edge(ax, ay, bx, by);
    const float one = 1.0F / static_cast<float>(area);
    const float nb = (b->near - a->near) * one;
    const float nc = (c->near - a->near) * one;
    const float right1 = (static_cast<float>(eb.right) * nb) + (static_cast<float>(ec.right) * nc);
    const float down1 = (static_cast<float>(eb.down) * nb) + (static_cast<float>(ec.down) * nc);
    float start = a->near + (static_cast<float>(eb.at) * nb) + (static_cast<float>(ec.at) * nc);

    const std::size_t across = static_cast<std::size_t>(width) * kFine;
    const std::uint32_t name = index + 1;
    const bool solid = material.cover == Cover::Solid;
    bool any = false;
    for (int y = y0; y <= y1; ++y)
    {
        float* nearRow = near.data() + (static_cast<std::size_t>(y) * across);
        std::uint32_t* whichRow = which.data() + (static_cast<std::size_t>(y) * across);
        // From where to where in this row: each edge lets in what is on one side of it.
        std::int64_t from = 0;
        std::int64_t to = x1 - x0;
        for (const Edge& e : {ea, eb, ec})
        {
            if (e.right > 0)
            {
                from = e.at >= 0 ? from : std::max(from, (-e.at + e.right - 1) / e.right);
            }
            else if (e.at < 0)
            {
                to = -1;
            }
            else if (e.right < 0)
            {
                to = std::min(to, e.at / -e.right);
            }
        }
        for (std::int64_t i = from; i <= to; ++i)
        {
            const auto x = static_cast<std::size_t>(x0 + i);
            const float here = start + (right1 * static_cast<float>(i));
            if (here <= nearRow[x])
            {
                continue;
            }
            if (!solid)
            {
                const V3 w = weigh(t, static_cast<float>(x) + 0.5F, static_cast<float>(y) + 0.5F);
                const float alpha = own(t, material, w).alpha;
                // Seen through: it is there in as many of a pixel's places as it is thick.
                constexpr std::array<std::uint8_t, 16> kOrder = {0, 8,  2, 10, 12, 4, 14, 6,
                                                                 3, 11, 1, 9,  15, 7, 13, 5};
                const float least =
                    material.cover == Cover::Mask
                        ? material.cutoff
                        : (static_cast<float>(kOrder[((static_cast<std::size_t>(y) & 3U) * 4) + (x & 3U)]) +
                           0.5F) /
                              16.0F;
                if (alpha < least)
                {
                    continue;
                }
            }
            nearRow[x] = here;
            whichRow[x] = name;
        }
        any = any || from <= to;
        ea.at += ea.down;
        eb.at += eb.down;
        ec.at += ec.down;
        start += down1;
    }
    if (any)
    {
        left = std::min(left, x0);
        right = std::max(right, x1 + 1);
        top = std::min(top, y0);
        bottom = std::max(bottom, y1 + 1);
    }
}

V3 Painter::Memory::shade(const Piece& piece, bool mirror, std::uint32_t index, float x,
                          float y) const noexcept
{
    const auto& t = shape->triangles[index];
    const Material& material = shape->materials[static_cast<std::size_t>(piece.material)];
    const V3 w = weigh(t, x, y);
    const V3 color = own(t, material, w).color;
    if (material.unlit)
    {
        return color;
    }
    const Corner& a = corners[t[0]];
    const Corner& b = corners[t[1]];
    const Corner& c = corners[t[2]];
    V3 n = normals[t[0]] * w.x + normals[t[1]] * w.y + normals[t[2]] * w.z;
    const float around = ((b.x - a.x) * (c.y - a.y)) - ((c.x - a.x) * (b.y - a.y));
    if (piece.faceted || !(dot(n, n) > 1e-20F))
    {
        // The triangle's own, turned to us.
        const float unit = scale * static_cast<float>(kFine);
        const auto place = [&](const Corner& k) {
            return V3{k.x / unit, -k.y / unit, kEye - (kEye / k.near)};
        };
        n = cross(place(b) - place(a), place(c) - place(a));
        n = n.z < 0.0F ? n * -1.0F : n;
    }
    else if ((around > 0.0F) != mirror) // we see its back
    {
        n = n * -1.0F;
    }
    return lit(normal(n), color) + material.glow;
}

void Painter::Memory::piece(std::size_t index)
{
    const Piece& piece = shape->pieces[index];
    const Material& material = shape->materials[static_cast<std::size_t>(piece.material)];
    const bool mirror = mirrored[index];
    for (std::uint32_t i = 0; i < piece.triangles; ++i)
    {
        triangle(material, piece.firstTriangle + i, mirror);
    }
}

void Painter::Memory::color()
{
    if (right <= left)
    {
        left = right = 0;
        return;
    }
    left /= kFine;
    top /= kFine;
    right = (right + kFine - 1) / kFine;
    bottom = (bottom + kFine - 1) / kFine;
    const std::size_t across = static_cast<std::size_t>(width) * kFine;
    const auto& pieces = shape->pieces;
    std::size_t current = 0;
    constexpr int kPlaces = kFine * kFine;
    for (int y = top; y < bottom; ++y)
    {
        for (int x = left; x < right; ++x)
        {
            struct Seen
            {
                std::uint32_t name = 0;
                int many = 0;
                int x = 0;
                int y = 0;
            };
            std::array<Seen, kPlaces> seen;
            std::size_t kinds = 0;
            int covered = 0;
            float closest = 0.0F;
            for (int fy = 0; fy < kFine; ++fy)
            {
                const std::size_t row = (static_cast<std::size_t>((y * kFine) + fy) * across) +
                                        (static_cast<std::size_t>(x) * kFine);
                for (int fx = 0; fx < kFine; ++fx)
                {
                    const std::size_t i = row + static_cast<std::size_t>(fx);
                    if (near[i] <= 0.0F)
                    {
                        continue;
                    }
                    ++covered;
                    closest = std::max(closest, near[i]);
                    std::size_t k = 0;
                    while (k < kinds && seen[k].name != which[i])
                    {
                        ++k;
                    }
                    if (k == kinds)
                    {
                        seen[kinds++] = {which[i], 0, 0, 0};
                    }
                    ++seen[k].many;
                    seen[k].x += fx;
                    seen[k].y += fy;
                }
            }
            if (covered == 0)
            {
                continue;
            }
            V3 sum;
            for (std::size_t k = 0; k < kinds; ++k)
            {
                const std::uint32_t index = seen[k].name - 1;
                if (index < pieces[current].firstTriangle ||
                    index >= pieces[current].firstTriangle + pieces[current].triangles)
                {
                    current = static_cast<std::size_t>(
                        std::ranges::upper_bound(pieces, index, {}, &Piece::firstTriangle) - pieces.begin() -
                        1);
                }
                const auto many = static_cast<float>(seen[k].many);
                sum = sum +
                      shade(pieces[current], mirrored[current], index,
                            static_cast<float>(x * kFine) + (static_cast<float>(seen[k].x) / many) + 0.5F,
                            static_cast<float>(y * kFine) + (static_cast<float>(seen[k].y) / many) + 0.5F) *
                          many;
            }
            const std::size_t i =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) + static_cast<std::size_t>(x);
            there[i] = static_cast<float>(covered) / static_cast<float>(kPlaces);
            deep[i] = kEye - (kEye / closest);
            colors[i] = sum * (1.0F / static_cast<float>(covered));
        }
    }
}

// Where one part of it is behind another, or meets it, a little less light comes: an arm is seen over a body
// of the same color.
void Painter::Memory::folds()
{
    const int reach = std::max(1, static_cast<int>(std::lround(scale * 1.1F)));
    const int slant = std::max(1, static_cast<int>(std::lround(scale * 0.8F)));
    const std::array<std::array<int, 2>, 4> ways = {
        {{reach, 0}, {0, reach}, {slant, slant}, {slant, -slant}}};
    const auto index = [&](int x, int y) {
        return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) + static_cast<std::size_t>(x);
    };
    for (int y = std::max(top, reach); y < std::min(bottom, height - reach); ++y)
    {
        for (int x = std::max(left, reach); x < std::min(right, width - reach); ++x)
        {
            const std::size_t i = index(x, y);
            if (there[i] <= 0.0F)
            {
                continue;
            }
            float hollow = 0.0F;
            for (const auto& way : ways)
            {
                const std::size_t a = index(x + way[0], y + way[1]);
                const std::size_t b = index(x - way[0], y - way[1]);
                if (there[a] > 0.0F && there[b] > 0.0F)
                {
                    hollow += std::clamp(deep[a] + deep[b] - (2.0F * deep[i]) - 0.35F, 0.0F, 3.0F);
                }
            }
            colors[i] = colors[i] * (1.0F - (0.26F * smooth(0.0F, 7.0F, hollow)));
        }
    }
}

// How far each pixel around it is from its edge: each pixel of the edge tells the ones near it.
void Painter::Memory::line()
{
    const float reach = (kOutline * scale) + 1.0F;
    const int far = static_cast<int>(std::ceil(reach));
    const auto index = [&](int x, int y) {
        return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) + static_cast<std::size_t>(x);
    };
    for (int y = top; y < bottom; ++y)
    {
        for (int x = left; x < right; ++x)
        {
            const float much = there[index(x, y)];
            if (much <= 0.0F)
            {
                continue;
            }
            const auto empty = [&](int px, int py) {
                return px >= 0 && py >= 0 && px < width && py < height && there[index(px, py)] <= 0.0F;
            };
            if (much >= 1.0F && !empty(x - 1, y) && !empty(x + 1, y) && !empty(x, y - 1) && !empty(x, y + 1))
            {
                continue;
            }
            const int x0 = std::max(0, x - far);
            const int x1 = std::min(width - 1, x + far);
            const float closer = much - 0.5F;
            for (int py = std::max(0, y - far); py <= std::min(height - 1, y + far); ++py)
            {
                float* row = apart.data() + index(0, py);
                const auto dy = static_cast<float>(py - y);
                for (int px = x0; px <= x1; ++px)
                {
                    const auto dx = static_cast<float>(px - x);
                    row[px] = std::min(row[px], std::sqrt((dx * dx) + (dy * dy)) - closer);
                }
            }
        }
    }
}

// On the ground, under it: as wide as it is seen, and smaller the higher it goes.
void Painter::Memory::shadow(float lift)
{
    const float half = static_cast<float>(right - left) * 0.5F / scale;
    const float middle = (static_cast<float>(right + left) * 0.5F / scale) - kFeetX;
    const float away = std::clamp(lift / 46.0F, 0.0F, 1.0F);
    const float wide = std::clamp(half * 0.92F, 9.0F, 36.0F) * mix(1.0F, 0.6F, away);
    const float tall = wide * 0.27F;
    const float much = mix(0.15F, 0.07F, away);
    const int y0 = std::max(0, static_cast<int>((kFeetY - 0.5F - (tall * 1.2F)) * scale));
    const int y1 = std::min(height, static_cast<int>((kFeetY - 0.5F + (tall * 1.2F)) * scale) + 1);
    const int x0 = std::max(0, static_cast<int>((kFeetX + middle - (wide * 1.2F)) * scale));
    const int x1 = std::min(width, static_cast<int>((kFeetX + middle + (wide * 1.2F)) * scale) + 1);
    for (int y = y0; y < y1; ++y)
    {
        for (int x = x0; x < x1; ++x)
        {
            const float ux = (((static_cast<float>(x) + 0.5F) / scale) - kFeetX - middle) / wide;
            const float uy = (kFeetY - ((static_cast<float>(y) + 0.5F) / scale) - 0.5F) / tall;
            const float e = std::sqrt((ux * ux) + (uy * uy));
            pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                   static_cast<std::size_t>(x)]
                .over(tone(0x1A1430), much * smooth(1.08F, 0.90F, e));
        }
    }
}

void Painter::Memory::into(bar::buddy::Picture& picture)
{
    picture.width = width;
    picture.height = height;
    picture.bgra.resize(pixels.size());
    for (std::size_t i = 0; i < pixels.size(); ++i)
    {
        Pixel& pixel = pixels[i];
        if (const float line = std::clamp((kOutline * scale) - apart[i] + 0.5F, 0.0F, 1.0F);
            line > 0.0F || there[i] > 0.0F)
        {
            pixel.over({1.0F, 1.0F, 1.0F}, there[i] > 0.0F ? 1.0F : line);
            pixel.over(colors[i], there[i]);
        }
        if (pixel.seen <= 0.002F)
        {
            picture.bgra[i] = 0;
            continue;
        }
        const float a = std::min(pixel.seen, 1.0F);
        const auto part = [a](float v) {
            return static_cast<std::uint32_t>((std::sqrt(std::clamp(v / a, 0.0F, 1.0F)) * a * 255.0F) + 0.5F);
        };
        picture.bgra[i] = (static_cast<std::uint32_t>((a * 255.0F) + 0.5F) << 24U) |
                          (part(pixel.color.x) << 16U) | (part(pixel.color.y) << 8U) | part(pixel.color.z);
    }
}

Painter::Painter()
    : m_memory(std::make_unique<Memory>())
{
}
Painter::~Painter() = default;
Painter::Painter(Painter&&) noexcept = default;
Painter& Painter::operator=(Painter&&) noexcept = default;

void Painter::draw(const Model& model, const State& state, const Fit& fit, float scale,
                   bar::buddy::Picture& into)
{
    if (!(scale > 0.0F) || !(scale <= 1200.0F / kWide))
    {
        into = {};
        return;
    }
    Memory& m = *m_memory;
    const Shape& shape = model.shape();
    m.shape = &shape;
    m.scale = scale;
    m.begin(static_cast<int>(std::ceil(kWide * scale)), static_cast<int>(std::ceil(kTall * scale)));
    pose(shape, movingOf(shape, state), m.joints);
    m.bend(seenAs(shape, state, fit));
    for (std::size_t i = 0; i < shape.pieces.size(); ++i)
    {
        m.piece(i);
    }
    m.color();
    if (m.right > m.left)
    {
        m.folds();
        m.line();
        m.shadow(state.pose.lift);
    }
    m.into(into);
    m.shape = nullptr;
}

} // namespace rmw::model
