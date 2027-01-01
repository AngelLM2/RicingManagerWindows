#include "rmw/bar/Buddy.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>

// How the companion is drawn. Its body is a list of round cones (a ball that grows or shrinks on its way from
// one place to another), turned to where it looks and seen from a little above. Each pixel asks every one of
// them near it how close to us it is there; the closest win, softly, so that they melt into one body with one
// light on it. Eyes, nose, stripes and patches lie on that body and turn with it.
namespace rmw::bar::buddy
{
namespace
{

constexpr float kPi = 3.14159265F;
constexpr float kFromAbove = 0.24F; // how far over it we look from, radians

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
constexpr float dot(V3 a, V3 b) noexcept
{
    return (a.x * b.x) + (a.y * b.y) + (a.z * b.z);
}
constexpr V3 cross(V3 a, V3 b) noexcept
{
    return {(a.y * b.z) - (a.z * b.y), (a.z * b.x) - (a.x * b.z), (a.x * b.y) - (a.y * b.x)};
}
V3 normal(V3 a) noexcept
{
    const float length = std::sqrt(dot(a, a));
    return length > 1e-6F ? a * (1.0F / length) : V3{0.0F, 0.0F, 1.0F};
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

// Colors are kept squared: light adds up as it does, and a square root brings them back.
using Tone = V3;
constexpr Tone tone(std::uint32_t hex) noexcept
{
    const auto part = [](std::uint32_t c) {
        const float v = static_cast<float>(c & 0xFFU) / 255.0F;
        return v * v;
    };
    return {part(hex >> 16U), part(hex >> 8U), part(hex)};
}
Tone tone(const domain::Color& c) noexcept
{
    return tone((static_cast<std::uint32_t>(c.r) << 16U) | (static_cast<std::uint32_t>(c.g) << 8U) | c.b);
}

// e to the x, close enough for a weight (within a few thousandths).
float quickExp(float x) noexcept
{
    const float t = std::clamp(x, -80.0F, 80.0F) * 1.44269504F;
    const float whole = std::floor(t);
    const float rest = t - whole;
    const float bits = 1.0F + (rest * (0.69565F + (rest * (0.226067F + (rest * 0.0782834F)))));
    return bits *
           std::bit_cast<float>(static_cast<std::uint32_t>(static_cast<std::int32_t>(whole) + 127) << 23U);
}

enum Group : std::uint8_t
{
    kBody,
    kHead,
    kSnout, // its muzzle and cheeks: no patch of the head reaches them
    kLimb,
    kEar,
    kTail,
    kCloth,
    kToy,
    kGroups,
};

struct Part
{
    V3 a;
    V3 b;
    float ra = 1.0F;
    float rb = 1.0F;
    Tone ca;
    Tone cb;           // from `turn` of the way on
    float turn = 2.0F; // past the end: one color
    Group group = kBody;
    float edge = 1.0F; // how much it swells what is next to it: many small ones together, little each
};

// Three directions: right, up and forward of something, as we see them.
struct Frame
{
    V3 r{1.0F, 0.0F, 0.0F};
    V3 u{0.0F, 1.0F, 0.0F};
    V3 f{0.0F, 0.0F, 1.0F};

    [[nodiscard]] V3 out(V3 v) const noexcept { return r * v.x + u * v.y + f * v.z; }
    [[nodiscard]] V3 in(V3 v) const noexcept { return {dot(v, r), dot(v, u), dot(v, f)}; }
};

// Another color on the body or the head: where its surface looks some way.
struct Patch
{
    Group group = kHead;
    V3 to; // in its frame
    V3 across;
    V3 along;
    float wide = 0.3F;
    float tall = 0.3F;
    Tone color;
    float soft = 0.12F;
};

struct Colors
{
    Tone coat;
    Tone second; // stripes, patches, points
    Tone light;  // belly, muzzle
    Tone inner;  // of the ears
    Tone nose;
    Tone iris;
    Tone irisDark;
    int marks = 0; // which markings
};

struct Coats
{
    Coat coat;
    Colors colors;
};

enum Marks : int
{
    kPlain = 0,
    kStripes,
    kPatches,
    kPoints,
    kSocks,
    kSaddle,
    kBlaze,
    kBack,
};

constexpr std::array<Coats, 5> kCats = {{
    {{"ginger", "Ginger", "Laranja"},
     {tone(0xF8A24E), tone(0xE27C24), tone(0xFFF4E4), tone(0xFFC9B4), tone(0xE27B78), tone(0xA6D94F),
      tone(0x5B9A2C), kStripes}},
    {{"gray", "Gray", "Cinza"},
     {tone(0xA4AEC0), tone(0x77839A), tone(0xF6F8FC), tone(0xF2C0C8), tone(0xC97C8C), tone(0xFFD05A),
      tone(0xD1922A), kStripes}},
    {{"night", "Night", "Noite"},
     {tone(0x2B2935), tone(0x1F1D27), tone(0x2B2935), tone(0x5A5066), tone(0x8A6F80), tone(0xFFC83A),
      tone(0xE08E12), kPlain}},
    {{"cookie", "Cookies and cream", "Biscoito"},
     {tone(0xFBF7F2), tone(0x4A4350), tone(0xFFFFFF), tone(0xF7B8BE), tone(0xE58A98), tone(0x74B7F2),
      tone(0x2A62A8), kPatches}},
    {{"mocha", "Mocha", "Café"},
     {tone(0xEFE0CB), tone(0x7A5644), tone(0xFFF8EC), tone(0xC98F86), tone(0x6B4438), tone(0x7CC4F0),
      tone(0x2B66A6), kPoints}},
}};
constexpr std::array<Coats, 4> kDogs = {{
    {{"caramel", "Caramel", "Caramelo"},
     {tone(0xE0A057), tone(0xB9752F), tone(0xFFEBCB), tone(0xD98E7A), tone(0x3A2A2A), tone(0x6B4226),
      tone(0x2A1810), kBlaze}},
    {{"spot", "Spot", "Malhado"},
     {tone(0xFBF6EE), tone(0x5A4238), tone(0xFFFFFF), tone(0xE3A49A), tone(0x33292C), tone(0x5B3B26),
      tone(0x22140E), kPatches}},
    {{"cocoa", "Cocoa", "Chocolate"},
     {tone(0x7C5140), tone(0x5D3A2E), tone(0xE3BE98), tone(0xB97766), tone(0x2C1D1C), tone(0xC58A3C),
      tone(0x5A3410), kSocks}},
    {{"cloud", "Cloud", "Nuvem"},
     {tone(0xDDE2EA), tone(0x8C97A8), tone(0xFFFFFF), tone(0xE8AEB6), tone(0x3A3F4C), tone(0x6FA8DC),
      tone(0x274F86), kSaddle}},
}};
constexpr std::array<Coats, 4> kRabbits = {{
    {{"snow", "Snow", "Neve"},
     {tone(0xFCFAF8), tone(0xE9DEDA), tone(0xFFFFFF), tone(0xF9B9C4), tone(0xF08FA2), tone(0x9C6B78),
      tone(0x33182A), kPlain}},
    {{"hazel", "Hazel", "Avelã"},
     {tone(0xC79A72), tone(0x9A6C48), tone(0xFBEBD6), tone(0xEDB1A4), tone(0xC8707A), tone(0x5E3D26),
      tone(0x23130B), kBack}},
    {{"dutch", "Dutch", "Bicolor"},
     {tone(0xFBF8F4), tone(0x5B5562), tone(0xFFFFFF), tone(0xF3B3BC), tone(0xE08896), tone(0x4A3A44),
      tone(0x18121A), kSaddle}},
    {{"lilac", "Lilac", "Lilás"},
     {tone(0xC3B9D6), tone(0x9A8DB6), tone(0xF6F2FC), tone(0xF2B7CB), tone(0xC97796), tone(0x6A4C93),
      tone(0x2C1B47), kPlain}},
}};
constexpr std::array<Coats, 4> kHamsters = {{
    {{"honey", "Honey", "Mel"},
     {tone(0xF0B45E), tone(0xC9812F), tone(0xFFF3DD), tone(0xF5B3A4), tone(0xE58A8A), tone(0x33221C),
      tone(0x120A08), kBack}},
    {{"pearl", "Pearl", "Pérola"},
     {tone(0xE9E6EC), tone(0x9E97AA), tone(0xFFFFFF), tone(0xF5BCC6), tone(0xEB92A2), tone(0x30263A),
      tone(0x100A16), kBack}},
    {{"cinnamon", "Cinnamon", "Canela"},
     {tone(0xC9794B), tone(0x94502B), tone(0xFFE9D2), tone(0xEDA595), tone(0xD27474), tone(0x2C1A14),
      tone(0x0E0705), kPatches}},
    {{"smoke", "Smoke", "Fumaça"},
     {tone(0x8D8A99), tone(0x5B5868), tone(0xF4F2F7), tone(0xE6AAB6), tone(0xD27E90), tone(0x221C28),
      tone(0x0A080E), kBack}},
}};

// (Of the four of the elements: `second`, what is of their element; `inner`, its light.)
constexpr std::array<Coats, 3> kBrasas = {{
    {{"ember", "Ember", "Brasa"},
     {tone(0xE9733A), tone(0x3B2230), tone(0xFFEBD6), tone(0xFFC24A), tone(0x2C1A22), tone(0xFFB52E),
      tone(0xC24A12), kSocks}},
    {{"ash", "Ash", "Cinza"},
     {tone(0x8C8592), tone(0x322C3A), tone(0xF3EEF4), tone(0xFF9A4A), tone(0x241E2A), tone(0xFF8B3A),
      tone(0xB0401A), kSocks}},
    {{"blue", "Blue flame", "Chama azul"},
     {tone(0x5A5F8E), tone(0x23223F), tone(0xE8ECFF), tone(0x66D6FF), tone(0x1B1A30), tone(0x7FE0FF),
      tone(0x2A78C8), kSocks}},
}};
constexpr std::array<Coats, 3> kMares = {{
    {{"river", "River", "Rio"},
     {tone(0xB98A63), tone(0x3FB6C9), tone(0xF0D9BC), tone(0x9BEAF2), tone(0x4A332C), tone(0x3B2A26),
      tone(0x171010), kPlain}},
    {{"sea", "Sea", "Mar"},
     {tone(0x7E93A8), tone(0x2F7FD8), tone(0xE6EEF4), tone(0x9ED2FF), tone(0x2E3644), tone(0x26303E),
      tone(0x0E141C), kPlain}},
    {{"dusk", "Dusk", "Entardecer"},
     {tone(0xC08A86), tone(0x8A6FE0), tone(0xFBE4DC), tone(0xCDBBFF), tone(0x4E3038), tone(0x3A2430),
      tone(0x170D14), kPlain}},
}};
constexpr std::array<Coats, 3> kBrotos = {{
    {{"forest", "Forest", "Mata"},
     {tone(0xE6C79C), tone(0x4E9F5B), tone(0xFFF1DA), tone(0x86C96A), tone(0x6B4438), tone(0x4A3222),
      tone(0x1C110A), kPlain}},
    {{"autumn", "Autumn", "Outono"},
     {tone(0xEBD0AE), tone(0xC8702F), tone(0xFFF3E0), tone(0xF0A848), tone(0x6A3F34), tone(0x4A2A1E),
      tone(0x1C0E08), kPlain}},
    {{"ipe", "Pink ipe", "Ipê-rosa"},
     {tone(0xE9CDBE), tone(0xC9588E), tone(0xFFF2EC), tone(0xF59BC0), tone(0x6E3B48), tone(0x4C2634),
      tone(0x1E0C14), kPlain}},
}};
constexpr std::array<Coats, 3> kFaiscas = {{
    {{"storm", "Storm", "Tempestade"},
     {tone(0x5B4B9A), tone(0xF6A93B), tone(0xF1D8C8), tone(0xFFE27A), tone(0x3A2440), tone(0x53D8F0),
      tone(0x1B7FA8), kPlain}},
    {{"aurora", "Aurora", "Aurora"},
     {tone(0x2F5D73), tone(0x56D9A8), tone(0xE9DCD2), tone(0xC4FFD9), tone(0x1E3038), tone(0xFFC857),
      tone(0xC07F1A), kPlain}},
    {{"sunset", "Sunset", "Crepúsculo"},
     {tone(0x6A3555), tone(0xFF7F6B), tone(0xF6DACB), tone(0xFFD0A8), tone(0x3A1A2C), tone(0xC9A3FF),
      tone(0x6B45B8), kPlain}},
}};

template <std::size_t N>
constexpr std::array<Coat, N> namesOf(const std::array<Coats, N>& coats)
{
    std::array<Coat, N> names{};
    for (std::size_t i = 0; i < N; ++i)
    {
        names[i] = coats[i].coat;
    }
    return names;
}
constexpr auto kCatNames = namesOf(kCats);
constexpr auto kDogNames = namesOf(kDogs);
constexpr auto kRabbitNames = namesOf(kRabbits);
constexpr auto kHamsterNames = namesOf(kHamsters);
constexpr auto kBrasaNames = namesOf(kBrasas);
constexpr auto kMareNames = namesOf(kMares);
constexpr auto kBrotoNames = namesOf(kBrotos);
constexpr auto kFaiscaNames = namesOf(kFaiscas);

template <std::size_t N>
const Colors& pick(const std::array<Coats, N>& coats, std::string_view id)
{
    const auto found = std::ranges::find(coats, id, [](const Coats& one) { return one.coat.id; });
    return found != coats.end() ? found->colors : coats.front().colors;
}

const Colors& colorsOf(const Look& look)
{
    switch (look.kind)
    {
    case Kind::Dog:
        return pick(kDogs, look.coat);
    case Kind::Rabbit:
        return pick(kRabbits, look.coat);
    case Kind::Hamster:
        return pick(kHamsters, look.coat);
    case Kind::Brasa:
        return pick(kBrasas, look.coat);
    case Kind::Mare:
        return pick(kMares, look.coat);
    case Kind::Broto:
        return pick(kBrotos, look.coat);
    case Kind::Faisca:
        return pick(kFaiscas, look.coat);
    case Kind::Cat:
        break;
    }
    return pick(kCats, look.coat);
}

// What each of them is like.
struct Build
{
    float head = 15.0F;
    float headWide = 3.0F;
    float hip = 10.5F;
    float chest = 9.2F;
    float length = 17.0F;
    float leg = 11.0F;
    float legRound = 3.7F;
    float paw = 4.2F;
    float eyeOut = 0.45F; // from the middle, radians
    float eyeUp = 0.02F;
    float eyeWide = 4.3F;
    float eyeTall = 5.1F;
};
constexpr std::array<Build, kKinds> kBuilds = {{
    {.head = 14.6F,
     .headWide = 3.3F,
     .hip = 8.8F,
     .chest = 7.3F,
     .length = 18.0F,
     .leg = 11.5F,
     .legRound = 3.0F,
     .paw = 3.7F,
     .eyeOut = 0.52F,
     .eyeUp = -0.04F,
     .eyeWide = 5.0F,
     .eyeTall = 6.1F},
    {.head = 14.6F,
     .headWide = 3.0F,
     .hip = 8.9F,
     .chest = 8.2F,
     .length = 18.0F,
     .leg = 11.5F,
     .legRound = 3.3F,
     .paw = 4.0F,
     .eyeOut = 0.52F,
     .eyeUp = 0.06F,
     .eyeWide = 3.8F,
     .eyeTall = 4.8F},
    {.head = 14.6F,
     .headWide = 2.8F,
     .hip = 11.0F,
     .chest = 7.8F,
     .length = 11.5F,
     .leg = 5.4F,
     .legRound = 3.0F,
     .paw = 3.3F,
     .eyeOut = 0.62F,
     .eyeUp = 0.02F,
     .eyeWide = 3.9F,
     .eyeTall = 5.0F},
    {.head = 14.6F,
     .headWide = 4.4F,
     .hip = 13.4F,
     .chest = 12.4F,
     .length = 6.5F,
     .leg = 3.2F,
     .legRound = 2.5F,
     .paw = 2.8F,
     .eyeOut = 0.52F,
     .eyeUp = 0.10F,
     .eyeWide = 3.5F,
     .eyeTall = 4.3F},
    // Brasa: all legs, a slim body, a narrow face.
    {.head = 12.2F,
     .headWide = 1.8F,
     .hip = 7.0F,
     .chest = 7.2F,
     .length = 16.0F,
     .leg = 20.5F,
     .legRound = 2.4F,
     .paw = 3.1F,
     .eyeOut = 0.56F,
     .eyeUp = 0.10F,
     .eyeWide = 3.9F,
     .eyeTall = 4.7F},
    // Mare: a barrel on short legs, a long blunt face.
    {.head = 12.4F,
     .headWide = 2.2F,
     .hip = 12.6F,
     .chest = 10.8F,
     .length = 16.0F,
     .leg = 6.6F,
     .legRound = 3.4F,
     .paw = 3.8F,
     .eyeOut = 0.74F,
     .eyeUp = 0.30F,
     .eyeWide = 2.9F,
     .eyeTall = 3.3F},
    // Broto: a shell on four small feet.
    {.head = 10.8F,
     .headWide = 1.8F,
     .hip = 11.0F,
     .chest = 9.0F,
     .length = 12.0F,
     .leg = 5.6F,
     .legRound = 2.9F,
     .paw = 3.3F,
     .eyeOut = 0.60F,
     .eyeUp = 0.10F,
     .eyeWide = 3.3F,
     .eyeTall = 4.2F},
    // Faisca: light, long in the arm, its face in the middle of a mane.
    {.head = 12.0F,
     .headWide = 2.4F,
     .hip = 7.6F,
     .chest = 7.0F,
     .length = 13.0F,
     .leg = 10.5F,
     .legRound = 2.6F,
     .paw = 3.3F,
     .eyeOut = 0.46F,
     .eyeUp = 0.00F,
     .eyeWide = 4.3F,
     .eyeTall = 4.9F},
}};

// All of it at one instant, as we see it: x to the right and y up from its feet, z towards us.
struct Figure
{
    std::vector<Part> parts;
    std::vector<Patch> patches;
    Frame head;
    Frame body;
    V3 headAt;
    V3 bodyAt;
    float bodyRound = 10.0F;
    float bodyLong = 16.0F;
    float headRound = 15.0F; // its three half sizes
    float headWide = 18.0F;
    float turned = 0.0F; // of the toy
    float ground = 0.0F; // how far its shadow is below it
    V3 palm;             // the paw put out towards us: its pads are seen
    float palmRound = 0.0F;
    float palmSeen = 0.0F;
    float palmTurn = 0.0F; // where its toes point
};

class Maker
{
public:
    Maker(const Look& look, const Pose& pose)
        : m_look(look)
        , m_pose(pose)
        , m_build(kBuilds[static_cast<std::size_t>(look.kind)])
        , m_colors(colorsOf(look))
    {
    }

    Figure make();

private:
    [[nodiscard]] V3 at(float forward, float up, float side) const noexcept { return {forward, up, side}; }
    void add(V3 a, V3 b, float ra, float rb, Tone ca, Tone cb, float turn, Group group)
    {
        m_figure.parts.push_back({a, b, ra, rb, ca, cb, turn, group});
    }
    void add(V3 a, V3 b, float ra, float rb, Tone color, Group group)
    {
        add(a, b, ra, rb, color, color, 2.0F, group);
    }
    void legs(V3 hip, V3 chest, float hipRound, float chestRound);
    void element(V3 hip, V3 chest, float hipRound, float chestRound);
    void tail(V3 hip, V3 spine, float hipRound);
    void ears(float round, float wide);
    void face(float round, float wide);
    void scarf(V3 chest, float chestRound);
    void toy();
    void markings();
    void patch(Group group, float side, float up, float wide, float tall, float turn, Tone color,
               float soft = 0.14F);
    void see();

    const Look& m_look;
    const Pose& m_pose;
    const Build& m_build;
    const Colors& m_colors;
    Figure m_figure;
    // Its own directions, before it is seen: x forward, y up, z to its left... all in one place, `see` turns
    // them.
    V3 m_headAt;
    V3 m_bodyAt;
    Frame m_headFrame; // in its own directions
    V3 m_palm; // of the paw that is put out
    float m_palmRound = 0.0F;
    float m_palmSeen = 0.0F;
    V3 m_belly{0.0F, -1.0F, 0.0F};
    V3 m_spine{1.0F, 0.0F, 0.0F};
};

// Its own directions: x forward, y up, z to its right.
Figure Maker::make()
{
    const Build& b = m_build;
    const Pose& p = m_pose;
    const float curled = p.ball;
    const auto blend = [&](V3 stand, V3 sit, V3 lie, V3 bow) {
        return mix(mix(mix(stand, sit, p.sit), lie, p.lie), bow, p.bow);
    };
    const float hipRound = mix(b.hip * (1.0F + (0.02F * p.breath)), b.hip * 1.15F, curled);
    const float chestRound = mix(b.chest * (1.0F + (0.02F * p.breath)), b.hip * 1.15F, curled);
    V3 hip = blend(at(-b.length * 0.5F, b.leg + (b.hip * 0.90F), 0), at(-3.5F, b.hip * 0.94F, 0),
                   at(-b.length * 0.52F, b.hip * 0.84F, 0),
                   at(-b.length * 0.5F, b.leg + (b.hip * 0.9F) + 2.0F, 0));
    V3 chest = blend(
        at(b.length * 0.5F, b.leg + (b.chest * 1.06F), 0), at(1.5F, (b.hip * 0.94F) + (b.length * 0.72F), 0),
        at(b.length * 0.5F, b.chest * 0.78F, 0), at((b.length * 0.5F) + 4.0F, b.chest * 0.8F, 0));
    V3 head =
        blend(chest + at(b.head * 0.82F, b.head * 0.98F, 0),
              chest + at(2.6F, (b.head * 0.80F) + (b.chest * 0.42F), 0),
              chest + at(b.head * 0.88F, (b.head * 0.40F), 0), chest + at(b.head * 0.86F, b.head * 0.34F, 0));
    if (m_look.kind == Kind::Hamster)
    {
        head = blend(chest + at(6.5F, 5.5F, 0), chest + at(2.0F, 9.5F, 0), chest + at(7.0F, 2.5F, 0),
                     chest + at(7.0F, 2.0F, 0));
    }
    // A gallop rocks it: the chest over the hips and back, the spine round and then long.
    {
        const float stands = (1.0F - p.sit) * (1.0F - p.lie);
        const float rocks = p.pitch * stands;
        const float long_ = -p.gather * stands * b.length * 0.10F;
        hip = hip + at(-long_, -rocks * 0.55F, 0);
        chest = chest + at(long_, rocks * 0.55F, 0);
        head = head + at(long_ * 1.2F, rocks * 0.30F, 0); // it holds its head steadier than its back
    }
    head.y = std::max(head.y + (0.35F * p.breath), b.head * 0.93F);
    float headRound = b.head;
    float headWide = b.head + b.headWide;
    if (curled > 0.0F)
    {
        const float round = b.hip * 1.32F;
        const V3 middle = at(0, round, 0);
        hip = mix(hip, middle + at(-2.0F, 0, 0), curled);
        chest = mix(chest, middle + at(1.5F, 0, 0), curled);
        head = mix(head, middle + at(4.5F, 1.5F, 0), curled);
        headRound = mix(headRound, round * 0.94F, curled);
        headWide = mix(headWide, round * 1.0F, curled);
    }
    m_spine = normal(chest - hip + at(0.001F, 0, 0));
    m_belly = {m_spine.y, -m_spine.x, 0.0F};

    // The head looks its own way.
    {
        const float yaw = p.headYaw;
        const float pitch = p.headPitch - (0.1F * (1.0F - p.sit)) - (0.12F * p.lie);
        V3 f{std::cos(yaw) * std::cos(pitch), std::sin(pitch), std::sin(yaw) * std::cos(pitch)};
        V3 r = normal(cross(V3{0.0F, 1.0F, 0.0F}, f) * -1.0F); // to its right: +z when it looks along x
        V3 u = normal(cross(f, r) * -1.0F);
        const float roll = p.headRoll;
        const V3 r2 = r * std::cos(roll) + u * std::sin(roll);
        const V3 u2 = u * std::cos(roll) - r * std::sin(roll);
        m_headFrame = {r2, u2, f};
    }
    m_headAt = head;
    m_bodyAt = mix(hip, chest, 0.5F);
    m_figure.bodyRound = (hipRound + chestRound) * 0.5F;
    m_figure.bodyLong = (std::sqrt(dot(chest - hip, chest - hip)) + hipRound + chestRound) * 0.5F;
    m_figure.headRound = headRound;
    m_figure.headWide = headWide;

    const Tone coat = m_colors.coat;
    add(hip, chest, hipRound, chestRound, coat, kBody);
    if (m_look.kind != Kind::Hamster)
    {
        add(chest, mix(chest, head, 0.75F), chestRound * 0.86F, b.head * 0.55F, coat, kBody); // the neck
    }
    const float half = headWide - headRound;
    add(head - m_headFrame.r * half, head + m_headFrame.r * half, headRound, headRound, coat, kHead);
    legs(hip, chest, hipRound, chestRound);
    element(hip, chest, hipRound, chestRound);
    tail(hip, m_spine, hipRound);
    ears(headRound, headWide);
    face(headRound, headWide);
    if (m_look.wearsScarf && curled < 0.6F)
    {
        scarf(chest, chestRound);
    }
    markings();
    see();
    toy();
    return std::move(m_figure);
}

void Maker::legs(V3 hip, V3 chest, float hipRound, float chestRound)
{
    const Build& b = m_build;
    const Pose& p = m_pose;
    const bool socks = m_colors.marks == kSocks || m_colors.marks == kPatches || m_colors.marks == kBlaze ||
                       m_colors.marks == kStripes || m_colors.marks == kSaddle;
    const bool dipped = m_look.kind == Kind::Brasa || m_look.kind == Kind::Mare || m_look.kind == Kind::Faisca;
    const Tone paw = m_colors.marks == kPoints || dipped ? m_colors.second : socks ? m_colors.light : m_colors.coat;
    const float in = p.ball;
    for (int i = 0; i < 4; ++i)
    {
        const bool front = i < 2;
        const float side = i % 2 == 0 ? -1.0F : 1.0F;
        const Leg& leg = p.legs[static_cast<std::size_t>(i)];
        // The two of its far side are in its shade: four legs, not a heap of them.
        const float beyond = std::max(0.0F, -side * std::sin(p.yaw)) * (1.0F - p.sit) * (1.0F - p.ball) *
                             (1.0F - (front && side == p.hand ? p.points : 0.0F));
        const Tone shade{1.0F - (0.36F * beyond), 1.0F - (0.40F * beyond), 1.0F - (0.30F * beyond)};
        const auto shaded = [&](Tone c) { return Tone{c.x * shade.x, c.y * shade.y, c.z * shade.z}; };
        const Tone fur = shaded(m_colors.coat);
        const Tone foots = shaded(paw);
        const float reach = front ? (side < 0 ? p.reachLeft : p.reachRight) : 0.0F;
        V3 root;
        V3 stand;
        V3 sit;
        V3 lie;
        V3 bow;
        if (front)
        {
            root = chest + m_belly * (chestRound * 0.42F) + at(0, 0, side * chestRound * 0.55F);
            const float reachOf = b.leg * 1.12F;
            stand = at(chest.x + 0.5F + (leg.swing * reachOf), (b.paw * 0.82F) + (leg.lift * 7.5F),
                       side * chestRound * 0.52F);
            sit = at(chest.x + (chestRound * 0.72F) + 1.0F, (b.paw * 0.82F) + (leg.lift * 5.0F),
                     side * (b.paw * 0.98F));
            lie = at(chest.x + chestRound + 7.5F, b.paw * 0.78F, side * (b.paw * 1.15F));
            bow = at(chest.x + chestRound + 9.5F, b.paw * 0.78F, side * (b.paw * 1.2F));
            if (m_look.kind == Kind::Hamster)
            {
                sit = at(chest.x + (chestRound * 0.94F), chest.y - 1.5F,
                         side * 3.8F); // little hands on its chest
            }
        }
        else
        {
            root = hip + at(0, -hipRound * 0.12F, side * hipRound * 0.55F);
            const float reachOf = b.leg * 1.12F;
            stand = at(hip.x - 1.5F + (leg.swing * reachOf), (b.paw * 0.82F) + (leg.lift * 7.5F),
                       side * hipRound * 0.5F);
            sit = at(hip.x + (hipRound * 0.98F), b.paw * 0.78F, side * hipRound * 0.74F);
            lie = at(hip.x + (hipRound * 0.7F), b.paw * 0.76F, side * hipRound * 0.92F);
            bow = stand;
        }
        V3 foot = mix(mix(mix(stand, sit, p.sit), lie, p.lie), bow, p.bow);
        if (reach > 0.0F)
        {
            const V3 out = chest + at(chestRound + 6.0F, -4.0F + (p.reachUp * 13.0F),
                                      side * (chestRound * 0.55F + 6.5F));
            foot = mix(foot, out, std::min(reach, 1.0F));
        }
        float struck = 0.0F;
        if (front && side == p.hand && p.points > 0.0F && in < 1.0F)
        {
            struck = std::min(p.points, 1.0F) * p.hit;
            // Where that place of the screen is in its own directions (the other way round of `see`), no
            // farther than its arm goes. Down on the glass it is nearer to us, and larger.
            const float kTowardsUs = 15.0F + (9.0F * std::max(struck, 0.0F));
            const float up = std::cos(kFromAbove);
            const float down = std::sin(kFromAbove);
            const float high = ((p.handY - p.lift) * up) + (kTowardsUs * down);
            const float deep = (kTowardsUs * up) - ((p.handY - p.lift) * down);
            V3 hand{(p.handX * std::sin(p.yaw)) + (deep * std::cos(p.yaw)), high,
                    (deep * std::sin(p.yaw)) - (p.handX * std::cos(p.yaw))};
            const V3 arm = hand - root;
            const float length = std::sqrt(dot(arm, arm));
            constexpr float kLongest = 36.0F;
            hand = length > kLongest ? root + arm * (kLongest / length) : hand;
            foot = mix(foot, hand, std::min(p.points, 1.0F) * (1.0F - in));
        }
        if (in > 0.0F)
        {
            root = mix(root, hip, in);
            foot = mix(foot, hip + at(front ? 5.0F : -2.0F, -3.0F, side * 4.0F), in);
        }
        const float pawRound = mix(b.paw * (1.0F + (0.46F * std::max(struck, 0.0F))), b.paw * 0.6F, in);
        const float round = mix(b.legRound * (1.0F + (0.10F * std::max(struck, 0.0F))), b.legRound * 0.6F, in);
        if (!front)
        {
            // The thigh: round, most of all when it sits.
            const float thigh = hipRound * mix(0.52F, 0.66F, std::max(p.sit, p.lie)) * (1.0F - (0.5F * in));
            const V3 knee = mix(root, foot, 0.22F) + at(mix(0.0F, 2.0F, p.sit), 0, side * 0.8F);
            add(root, knee, thigh, thigh * 0.82F, fur, kLimb);
        }
        // Two bones: as the foot comes near, the elbow goes back and the knee forward.
        const V3 whole = foot - root;
        const float away = std::sqrt(dot(whole, whole));
        const float bones = front ? (b.leg + chestRound * 0.9F) : (b.leg + hipRound * 0.8F);
        const float folds = std::sqrt(std::max((bones * bones) - (away * away), 0.0F)) * 0.34F * (1.0F - p.sit) *
                            (1.0F - p.lie) * (1.0F - in) * (front ? 1.0F - p.points : 1.0F);
        const V3 joint = mix(root, foot, 0.52F) + at(front ? -folds : folds * 0.9F, 0, 0);
        add(root, joint, front ? round * 1.16F : round * 1.25F, round * 1.02F, fur, fur, 2.0F, kLimb);
        // (The wolf's stockings go all the way up.)
        const bool stockings = m_look.kind == Kind::Brasa;
        add(joint, foot, round * 1.02F, round * 0.94F, stockings ? foots : fur, foots,
            m_look.kind == Kind::Mare ? 0.80F : 0.42F, kLimb);
        if (!front && m_look.kind == Kind::Rabbit)
        {
            const float flat = 1.0F - (leg.lift * 0.8F);
            add(foot + at(-3.5F, (1.0F - flat) * -4.0F, 0), foot + at(5.0F, 0, 0), pawRound * 0.92F,
                pawRound * 0.98F, foots, kLimb);
        }
        else
        {
            add(foot, foot + at(1.7F, -0.2F, 0), pawRound, pawRound * 0.95F, foots, kLimb);
        }
        if (front && side == p.hand)
        {
            m_palm = foot;
            m_palmRound = pawRound;
            m_palmSeen = p.points * (1.0F - in);
        }
    }
}

// What each of the four has of its element.
void Maker::element(V3 hip, V3 chest, float hipRound, float chestRound)
{
    const Pose& p = m_pose;
    const Colors& c = m_colors;
    const Frame& h = m_headFrame;
    const float in = p.ball;
    const float head = m_figure.headRound;
    const auto on = [&](float out, float up, float forward) {
        return m_headAt + h.r * (out * m_figure.headWide) + h.u * (up * head) + h.f * (forward * head);
    };
    switch (m_look.kind)
    {
    case Kind::Brasa: {
        // The dark mane down its nape, glowing at its edge.
        if (in > 0.6F)
        {
            break;
        }
        for (int i = 0; i < 6; ++i)
        {
            // From between its ears to its shoulders, dark at the root, and the tips alight.
            const float along = static_cast<float>(i) / 5.0F;
            const V3 top = on(0.0F, std::cos(along * 1.9F) * 0.94F, -std::sin(along * 1.9F) * 0.94F);
            const V3 root = mix(top, mix(chest, hip, 0.30F) + at(0, chestRound * 0.86F, 0), smooth(0.62F, 1.0F, along));
            const V3 out = normal(root - mix(m_headAt, chest, along) + at(-0.5F, 2.0F, 0));
            const float flick = std::sin((p.glow * 9.0F) + (along * 7.0F));
            const float tall = (10.5F - (2.6F * std::abs(along - 0.35F)) + (flick * 1.1F)) * (1.0F - in);
            const V3 tip = root + out * tall + at(-p.earsLag * 4.0F, 0, flick * 1.3F);
            add(root, mix(root, tip, 0.62F), 4.5F, 2.9F, c.second, kCloth);
            add(mix(root, tip, 0.45F), tip, 2.9F, 0.7F, mix(c.inner, tone(0xFF5A1F), m_look.coat == "blue" ? 0.0F : 0.55F),
                c.inner, 0.55F, kToy);
            m_figure.parts.back().edge = 0.6F;
            m_figure.parts[m_figure.parts.size() - 2].edge = 0.5F;
        }
        break;
    }
    case Kind::Mare: {
        // A wave that stands on its head and curls forward, and never falls.
        const float sway = std::sin(p.glow * 2.6F) * 0.10F;
        V3 from = on(0.0F, 0.74F, -0.46F);
        float angle = 1.72F + sway; // up, then over
        const float size = 1.0F - (0.5F * in);
        constexpr std::array<float, 8> kRound = {5.0F, 4.6F, 4.1F, 3.5F, 2.9F, 2.4F, 2.0F, 1.7F};
        for (std::size_t i = 0; i + 1 < kRound.size(); ++i)
        {
            const V3 way = h.f * std::cos(angle) + h.u * std::sin(angle);
            const V3 to = from + way * (4.1F * size);
            add(from, to, kRound[i] * size, kRound[i + 1] * size, c.second, i >= 5 ? Tone{1.0F, 1.0F, 1.0F} : i >= 3 ? mix(c.second, c.inner, 0.6F) : c.second,
                0.1F, i >= 5 ? kToy : kCloth);
            from = to;
            angle -= (i < 2 ? 0.16F : 0.50F) + (0.05F * std::sin((p.glow * 3.1F) + static_cast<float>(i)));
        }
        break;
    }
    case Kind::Broto: {
        // The shell: plates like leaves, one over the other, from its hips to its shoulders.
        const V3 spine = normal(chest - hip + at(0.001F, 0, 0));
        const V3 over{-spine.y, spine.x, 0.0F};
        constexpr int kPlates = 5;
        for (int i = 0; i < kPlates; ++i)
        {
            const float along = static_cast<float>(i) / (kPlates - 1);
            const float round = mix(hipRound, chestRound, along) * (1.05F + (0.16F * std::sin(along * kPi))) + 1.2F;
            const V3 middle = mix(hip - spine * (hipRound * 0.55F), chest + spine * (chestRound * 0.22F), along) +
                              over * (2.1F * (1.0F - in));
            const Tone plate = i % 2 == 0 ? c.second : mix(c.second, c.inner, 0.62F);
            const float half = round * 0.34F;
            add(middle - at(0, 0, half), middle + at(0, 0, half), round * 0.90F, round * 0.90F, plate,
                i % 2 == 0 ? kCloth : kTail);
        }
        break;
    }
    case Kind::Faisca: {
        // The mane: locks all around its face, each one apart from the others when it is charged.
        constexpr int kLocks = 13;
        const float charged = std::clamp(0.35F + (p.hit * 0.9F) + (0.12F * std::sin(p.glow * 7.0F)), 0.0F, 1.3F);
        for (int i = 0; i < kLocks; ++i)
        {
            const float turn = (static_cast<float>(i) + 0.5F) * 2.0F * kPi / kLocks;
            const float flick = std::sin((p.glow * 8.0F) + (static_cast<float>(i) * 2.1F)) * 0.07F;
            const float ox = std::sin(turn + flick);
            const float oy = std::cos(turn + flick);
            if (oy < -0.86F)
            {
                continue; // its chin is free
            }
            const V3 root = m_headAt + h.r * (ox * m_figure.headWide * 0.70F) + h.u * (oy * head * 0.70F) - h.f * (head * 0.22F);
            const V3 way = normal(h.r * ox + h.u * (oy + 0.12F) - h.f * (0.42F + (p.earsLag * 0.5F)));
            const float tall = (9.6F + (i % 2 == 0 ? 2.4F : 0.0F)) * (0.84F + (0.26F * charged)) * (1.0F - (0.55F * in));
            add(root, root + way * tall, 5.4F, 1.9F, c.second, c.inner, 0.74F, kCloth);
            m_figure.parts.back().edge = 0.30F;
        }
        break;
    }
    default:
        break;
    }
}

void Maker::tail(V3 hip, V3 spine, float hipRound)
{
    const Pose& p = m_pose;
    const Tone coat = m_colors.coat;
    const V3 back = spine * -1.0F;
    if (m_look.kind == Kind::Rabbit)
    {
        const V3 root = hip + mix(at(-hipRound * 0.92F, 2.5F, 0), at(-hipRound * 0.98F, -1.5F, 0), p.sit);
        add(root, root + at(-0.8F, 0.8F, p.tailSway * 1.5F), 4.9F, 4.3F, m_colors.light, kTail);
        return;
    }
    if (m_look.kind == Kind::Hamster)
    {
        const V3 root = hip + at(-hipRound * 0.98F, -hipRound * 0.35F, 0);
        add(root, root + at(-1.6F, 0.4F, 0), 1.8F, 1.3F, m_colors.inner, kTail);
        return;
    }
    if (m_look.kind == Kind::Mare)
    {
        return; // it has none
    }
    if (m_look.kind == Kind::Broto)
    {
        // Short, with a flower at its end.
        const V3 root = hip + mix(at(-hipRound * 1.02F, -2.0F, 0), at(-hipRound * 1.0F, -5.0F, 0), p.sit);
        const V3 end = root + at(-7.5F, 2.5F + (p.tailLift * 7.0F), p.tailSway * 9.0F) * (1.0F - (0.7F * p.ball));
        add(root, end, 3.2F, 1.9F, m_colors.coat, kTail);
        if (p.ball < 0.5F)
        {
            for (int i = 0; i < 5; ++i)
            {
                const float turn = (static_cast<float>(i) * 2.0F * kPi / 5.0F) + 0.3F;
                const V3 petal = end + at(-0.6F + (std::cos(turn) * 1.1F), std::sin(turn) * 3.0F + 1.0F, std::cos(turn) * 3.0F);
                add(petal, petal, 2.5F, 2.5F, tone(0xFFC93C), kCloth);
            }
            add(end + at(0, 1.0F, 0), end + at(-2.2F, 1.4F, 0), 1.9F, 1.7F, tone(0xF08A2C), kToy);
        }
        return;
    }
    const bool wolf = m_look.kind == Kind::Brasa;
    const bool dog = m_look.kind == Kind::Dog || wolf;
    constexpr int kJoints = 7;
    const float piece = (wolf ? 18.0F : dog ? 21.0F : 33.0F) / kJoints * (1.0F - (0.45F * p.ball));
    V3 from = hip + back * (hipRound * mix(0.82F, 0.4F, p.sit)) +
              at(-hipRound * 0.45F * p.sit, mix(2.0F, -hipRound * 0.42F, p.sit), 0);
    // Behind it and up when it stands; around its side, on the ground, when it sits or sleeps.
    const float down = dog ? p.lie : std::max(p.sit * (1.0F - p.tailLift), p.lie);
    float angle = mix(0.25F + (p.tailLift * 1.35F), 0.02F, down);
    float around = 0.0F;
    const Tone tip = m_colors.marks == kStripes || m_colors.marks == kPoints || m_colors.marks == kPatches
                         ? m_colors.second
                     : dog ? m_colors.light
                           : coat;
    for (int i = 0; i < kJoints; ++i)
    {
        const float along = static_cast<float>(i) / kJoints;
        const float sway = p.tailSway * (0.35F + (along * 0.9F));
        const float flat = std::cos(angle);
        const V3 way =
            normal({-flat * std::cos(around + sway), std::sin(angle), flat * std::sin(around + sway)});
        V3 to = from + way * piece;
        const float round = dog ? mix(3.7F, 2.2F, along) : mix(3.1F, 2.5F, along);
        to.y = std::max(to.y, round * 0.9F);
        const float next =
            dog ? mix(3.7F, 2.2F, along + (1.0F / kJoints)) : mix(3.1F, 2.5F, along + (1.0F / kJoints));
        const bool monkey = m_look.kind == Kind::Faisca;
        const bool striped = m_colors.marks == kStripes && i % 2 == 1;
        const Tone color = wolf                                       ? (i >= 4 ? m_colors.light : coat)
                           : monkey                                   ? (i >= kJoints - 2 ? m_colors.second : coat)
                           : i >= kJoints - 2                         ? tip
                           : striped                                  ? m_colors.second
                                                                      : coat;
        const float brush = wolf ? 1.0F + (0.75F * std::sin(along * kPi)) : monkey && i >= kJoints - 2 ? 1.45F : 1.0F;
        add(from, to, round * brush, next * (wolf ? brush : monkey && i == kJoints - 3 ? 1.45F : brush), color, kTail);
        from = to;
        angle += (dog ? 0.24F : 0.02F + (p.tailCurl * 0.3F)) * (1.0F - down);
        around += down * 0.34F;
    }
}

void Maker::ears(float round, float wide)
{
    const Pose& p = m_pose;
    const Frame& h = m_headFrame;
    const float in = p.ball;
    const bool points = m_colors.marks == kPoints;
    const Tone coat = points ? m_colors.second : m_colors.coat;
    for (const float side : {-1.0F, 1.0F})
    {
        const bool patched = m_colors.marks == kPatches && side > 0.0F;
        const Tone color =
            patched || (m_look.kind == Kind::Dog && m_colors.marks != kSocks) ? m_colors.second : coat;
        const auto on = [&](float out, float up, float forward) {
            return m_headAt + h.r * (side * out * wide) + h.u * (up * round) + h.f * (forward * round);
        };
        switch (m_look.kind)
        {
        case Kind::Cat: {
            const V3 root = on(0.56F, 0.66F, 0.05F);
            const V3 way =
                normal(h.u * mix(1.0F, 0.42F, p.earsBack) + h.r * (side * mix(0.36F, 0.85F, p.earsBack)) -
                       h.f * (0.12F + (0.85F * p.earsBack)));
            const float tall = 11.5F * (1.0F - (0.55F * in));
            add(root, root + way * tall, 6.6F, 1.5F, color, kEar);
            const V3 front = h.f * 3.9F;
            add(root + front + way * 1.8F, root + front * 0.50F + way * (tall * 0.74F), 3.6F, 0.9F,
                m_colors.inner, kEar);
            break;
        }
        case Kind::Dog: {
            const V3 root = on(0.66F, 0.62F, -0.02F);
            const float fly = p.earsUp;
            const V3 bend = root + h.r * (side * 4.6F) + h.u * (1.6F + (fly * 3.0F)) + h.f * 0.8F;
            const V3 end = bend + h.r * (side * (2.2F + (fly * 5.0F))) - h.u * (10.5F - (fly * 9.0F)) +
                           h.f * (2.0F - (p.earsLag * 6.0F) - (p.earsBack * 4.0F));
            add(root, bend, 4.6F, 4.2F, color, kEar);
            add(bend, end, 4.2F, 3.4F, color, kEar);
            break;
        }
        case Kind::Rabbit: {
            const V3 root = on(0.34F, 0.80F, -0.05F);
            const float lag = (p.earsLag * 0.62F) + (p.earsBack * 0.95F);
            V3 from = root;
            constexpr std::array<float, 4> kRound = {4.0F, 4.3F, 4.2F, 3.2F};
            for (std::size_t i = 0; i < 3; ++i)
            {
                const float bend = (lag * (0.45F + (0.42F * static_cast<float>(i)))) - (p.earsUp * 0.12F);
                const float open = side * (0.16F + (0.05F * static_cast<float>(i)) + (0.18F * p.earsBack));
                const V3 way = normal(h.u * std::cos(bend) - h.f * std::sin(bend) + h.r * open);
                const V3 to = from + way * (8.6F * (1.0F - (0.62F * in)));
                add(from, to, kRound[i], kRound[i + 1], color, kEar);
                if (i > 0 || in < 0.5F)
                {
                    const V3 front = h.f * 1.9F;
                    add(from + front + way * (i == 0 ? 4.0F : 0.0F),
                        to + front - way * (i == 2 ? 2.4F : 0.0F), 2.5F, i == 2 ? 2.0F : 2.5F, m_colors.inner,
                        kEar);
                }
                from = to;
            }
            break;
        }
        case Kind::Brasa: {
            // Tall and round at the end: it hears everything.
            const V3 root = on(0.58F, 0.62F, 0.0F);
            const V3 way = normal(h.u * mix(1.0F, 0.5F, p.earsBack) + h.r * (side * mix(0.46F, 0.8F, p.earsBack)) -
                                  h.f * (0.10F + (0.7F * p.earsBack) + (p.earsLag * 0.25F)));
            const float tall = 15.0F * (1.0F - (0.6F * in));
            add(root, root + way * tall, 5.6F, 2.3F, m_colors.coat, m_colors.second, 0.72F, kEar);
            const V3 front = h.f * 3.0F;
            add(root + front + way * 2.5F, root + front * 0.7F + way * (tall * 0.72F), 3.3F, 1.5F, m_colors.light, kEar);
            break;
        }
        case Kind::Mare: {
            const V3 root = on(0.70F, 0.62F, -0.30F);
            add(root, root + h.u * 2.4F + h.r * (side * 1.0F) - h.f * (p.earsBack * 2.0F), 3.1F, 2.6F, m_colors.coat, kEar);
            break;
        }
        case Kind::Broto: {
            // Two leaves.
            const V3 root = on(0.52F, 0.70F, -0.10F);
            const V3 way = normal(h.u * mix(1.0F, 0.4F, p.earsBack) + h.r * (side * 0.62F) - h.f * (0.15F + (p.earsLag * 0.5F)));
            const V3 half = root + way * (6.2F * (1.0F - (0.6F * in)));
            add(root, half, 2.0F, 4.0F, m_colors.second, kEar);
            add(half, half + way * (6.4F * (1.0F - (0.6F * in))), 4.0F, 0.9F, m_colors.second, kEar);
            break;
        }
        case Kind::Faisca:
            break; // under its mane
        case Kind::Hamster: {
            const V3 root = on(0.62F, 0.70F, -0.08F) - h.u * (p.earsBack * 2.0F);
            add(root, root + h.u * 1.4F + h.r * (side * 1.0F), 4.7F, 4.4F, color, kEar);
            add(root + h.f * 2.6F, root + h.f * 2.5F + h.u * 1.2F + h.r * (side * 0.8F), 2.9F, 2.7F,
                m_colors.inner, kEar);
            break;
        }
        }
    }
}

void Maker::face(float round, float wide)
{
    const Frame& h = m_headFrame;
    const auto on = [&](float out, float up, float forward) {
        return m_headAt + h.r * (out * wide) + h.u * (up * round) + h.f * (forward * round);
    };
    const Tone coat = m_colors.coat;
    switch (m_look.kind)
    {
    case Kind::Cat:
        add(on(0.0F, -0.38F, 0.66F), on(0.0F, -0.40F, 0.64F), 6.0F, 5.8F, coat, kSnout);
        break;
    case Kind::Dog:
        add(on(0.0F, -0.30F, 0.50F), on(0.0F, -0.34F, 0.96F), 7.6F, 5.9F, m_colors.light, kSnout);
        break;
    case Kind::Brasa:
        add(on(0.0F, -0.26F, 0.50F), on(0.0F, -0.34F, 1.22F), 7.0F, 3.9F, m_colors.coat, m_colors.light, 0.62F, kSnout);
        break;
    case Kind::Mare:
        // Long, high and blunt.
        add(on(-0.22F, -0.06F, 0.70F), on(0.22F, -0.06F, 0.70F), 9.4F, 9.4F, coat, kSnout);
        add(on(-0.26F, -0.06F, 1.16F), on(0.26F, -0.06F, 1.16F), 6.9F, 6.9F, coat, kSnout);
        add(on(-0.20F, -0.42F, 1.06F), on(0.20F, -0.42F, 1.06F), 6.0F, 6.0F, m_colors.light, kSnout);
        break;
    case Kind::Broto:
        add(on(0.0F, -0.22F, 0.56F), on(0.0F, -0.34F, 1.34F), 6.6F, 3.0F, coat, kSnout);
        break;
    case Kind::Faisca:
        // A bare face in the middle of the mane.
        add(on(-0.18F, -0.04F, 0.34F), on(0.18F, -0.04F, 0.34F), 9.4F, 9.4F, m_colors.light, kSnout);
        add(on(0.0F, -0.34F, 0.72F), on(0.0F, -0.36F, 0.76F), 4.9F, 4.7F, m_colors.light, kSnout);
        break;
    case Kind::Rabbit:
        for (const float side : {-1.0F, 1.0F})
        {
            add(on(side * 0.20F, -0.40F, 0.62F), on(side * 0.36F, -0.42F, 0.50F), 6.2F, 6.0F, coat, kSnout);
        }
        break;
    case Kind::Hamster:
        for (const float side : {-1.0F, 1.0F})
        {
            add(on(side * 0.34F, -0.38F, 0.56F), on(side * 0.54F, -0.42F, 0.34F), 7.8F, 7.4F, m_colors.light,
                kSnout);
        }
        break;
    }
}

void Maker::scarf(V3 chest, float chestRound)
{
    // A collar around its neck.
    const Tone color = tone(m_look.scarf);
    const V3 up = normal(m_headAt - chest);
    const bool hamster = m_look.kind == Kind::Hamster;
    // Where the ball of its head meets the one of its chest: a circle around its neck.
    const V3 apart = m_headAt - chest;
    const float away = std::max(std::sqrt(dot(apart, apart)), 1.0F);
    const float headRound = m_figure.headRound;
    const float along = std::clamp(((away * away) + (chestRound * chestRound) - (headRound * headRound)) / (2.0F * away),
                                   -chestRound * 0.45F, chestRound * 0.80F);
    const float circle = std::sqrt(std::max((chestRound * chestRound) - (along * along), 9.0F));
    const V3 middle = chest + up * (along - 0.4F);
    const V3 across{0.0F, 0.0F, 1.0F};
    const V3 front = normal(cross(across, up));
    const float round = circle + (hamster ? 0.3F : 0.5F);
    constexpr float kThick = 2.1F;
    constexpr int kPieces = 14;
    V3 from = middle + front * round;
    for (int i = 1; i <= kPieces; ++i)
    {
        const float turn = 2.0F * kPi * static_cast<float>(i) / kPieces;
        const V3 to = middle + front * (round * std::cos(turn)) + across * (round * std::sin(turn));
        add(from, to, kThick, kThick, color, kCloth);
        m_figure.parts.back().edge = 0.45F;
        from = to;
    }
}

void Maker::patch(Group group, float side, float up, float wide, float tall, float turn, Tone color,
                  float soft)
{
    // `side` and `up` in radians around the front of the head (or, on the body, around its back).
    Patch one;
    one.group = group;
    one.to = {std::sin(side) * std::cos(up), std::sin(up), std::cos(side) * std::cos(up)};
    const V3 r = normal(cross(V3{0.0F, 1.0F, 0.0F}, one.to));
    const V3 u = cross(one.to, r);
    one.across = r * std::cos(turn) + u * std::sin(turn);
    one.along = u * std::cos(turn) - r * std::sin(turn);
    one.wide = wide;
    one.tall = tall;
    one.color = color;
    one.soft = soft;
    m_figure.patches.push_back(one);
}

void Maker::markings()
{
    const Colors& c = m_colors;
    // Few, and each with a clean edge. (On the body: x to its right, y along its back, z out of its belly.)
    constexpr float kClean = 0.06F;
    const bool points = c.marks == kPoints;
    if (!points)
    {
        // (On four legs its belly is under it: seen from the side there is no line of it.)
        patch(kBody, 0.0F, 0.25F, mix(0.34F, 0.60F, std::max(m_pose.sit, m_pose.flop)), 0.95F, 0.0F, c.light,
              kClean);
    }
    switch (m_look.kind)
    {
    case Kind::Cat:
        if (points)
        {
            patch(kHead, 0.0F, -0.22F, 0.58F, 0.50F, 0.0F, c.second, 0.25F);
        }
        else
        {
            patch(kHead, 0.0F, -0.46F, 0.34F, 0.20F, 0.0F, c.light, kClean);
        }
        break;
    case Kind::Rabbit:
        patch(kHead, 0.0F, -0.46F, 0.38F, 0.22F, 0.0F, c.light, kClean);
        break;
    case Kind::Hamster:
        patch(kHead, 0.0F, -0.40F, 0.62F, 0.34F, 0.0F, c.light, kClean);
        break;
    case Kind::Brasa:
        patch(kHead, 0.0F, -0.55F, 0.62F, 0.32F, 0.0F, c.light, kClean);
        break;
    case Kind::Mare:
        // Two strokes of water on its cheeks.
        for (const float side : {-1.0F, 1.0F})
        {
            patch(kHead, side * 1.12F, -0.02F, 0.34F, 0.07F, side * 0.30F, c.second, 0.14F);
            patch(kHead, side * 1.16F, -0.26F, 0.26F, 0.06F, side * 0.30F, c.second, 0.14F);
        }
        break;
    case Kind::Broto:
    case Kind::Faisca:
    case Kind::Dog:
        break;
    }
    switch (c.marks)
    {
    case kStripes:
        for (const float side : {-1.0F, 0.0F, 1.0F})
        {
            patch(kHead, side * 0.25F, 0.86F - (0.05F * std::abs(side)), 0.060F, side == 0.0F ? 0.27F : 0.20F,
                  side * -0.10F, c.second, 0.20F);
        }
        for (const float side : {-1.0F, 1.0F})
        {
            for (const float along : {-0.50F, 0.0F})
            {
                patch(kBody, side * 2.35F, along, 0.62F, 0.10F, side * 0.06F, c.second, 0.20F);
            }
        }
        break;
    case kPatches:
        patch(kHead, 0.78F, 0.42F, 0.60F, 0.72F, 0.25F, c.second, kClean);
        patch(kBody, 2.5F, 0.0F, 0.80F, 0.55F, 0.3F, c.second, kClean);
        break;
    case kSaddle:
        if (m_look.kind == Kind::Rabbit)
        {
            for (const float side : {-1.0F, 1.0F})
            {
                patch(kHead, side * 1.05F, 0.20F, 0.70F, 0.95F, 0.0F, c.second, kClean);
            }
            patch(kBody, kPi, -0.55F, 1.3F, 0.62F, 0.0F, c.second, kClean);
        }
        else
        {
            patch(kBody, kPi, 0.0F, 0.95F, 0.95F, 0.0F, c.second, kClean);
            patch(kHead, 0.0F, 1.15F, 0.80F, 0.46F, 0.0F, c.second, kClean);
        }
        break;
    case kBlaze:
        patch(kHead, 0.0F, 0.42F, 0.12F, 0.66F, 0.0F, c.light, kClean);
        break;
    case kBack:
        patch(kHead, 0.0F, 1.20F, 0.40F, 0.46F, 0.0F, c.second, 0.12F);
        patch(kBody, kPi, 0.0F, 0.42F, 1.1F, 0.0F, c.second, 0.12F);
        break;
    default:
        break;
    }
}

// From its own directions to ours: stretched, turned, tilted, off the ground.
void Maker::see()
{
    const Pose& p = m_pose;
    const float yaw = p.yaw;
    const float thin = 1.0F / std::sqrt(p.squash);
    const float ballRound = m_build.hip * 1.32F;
    const float roll = p.roll - (p.spin * p.ball) + (p.flop * 2.75F);
    const float pivot = mix(mix(4.0F, ballRound, p.ball), m_build.hip * 1.02F, p.flop);
    const float up = std::cos(kFromAbove);
    const float in = std::sin(kFromAbove);
    const auto turn = [&](V3 v) {
        // Forward is towards us at yaw 0, to the right at a quarter turn; its right hand is then on our left.
        const V3 seen{(v.x * std::sin(yaw)) - (v.z * std::cos(yaw)), v.y,
                      (v.x * std::cos(yaw)) + (v.z * std::sin(yaw))};
        return V3{seen.x, (seen.y * up) - (seen.z * in), (seen.z * up) + (seen.y * in)};
    };
    const float cr = std::cos(roll);
    const float sr = std::sin(roll);
    const auto tilt = [&](V3 v) { return V3{(v.x * cr) + (v.y * sr), (v.y * cr) - (v.x * sr), v.z}; };
    const auto place = [&](V3 v) {
        V3 seen = turn({v.x * thin, v.y * p.squash, v.z * thin});
        seen.y -= pivot;
        seen = tilt(seen);
        seen.y += pivot + p.lift;
        return seen;
    };
    float lowest = 1000.0F;
    for (Part& part : m_figure.parts)
    {
        part.a = place(part.a);
        part.b = place(part.b);
        lowest = std::min({lowest, part.a.y - part.ra, part.b.y - part.rb});
    }
    // Turned over, it still lies on the ground.
    const float raise = std::max(p.flop, std::min(1.0F, std::abs(p.roll) * 2.0F)) * (p.lift - 1.5F - lowest);
    for (Part& part : m_figure.parts)
    {
        part.a.y += raise;
        part.b.y += raise;
    }
    const auto way = [&](V3 v) { return tilt(turn(v)); };
    m_figure.head = {way(m_headFrame.r), way(m_headFrame.u), way(m_headFrame.f)};
    m_figure.body = {way({0.0F, 0.0F, 1.0F}), way(m_spine), way(m_belly)};
    m_figure.headAt = place(m_headAt);
    m_figure.headAt.y += raise;
    m_figure.bodyAt = place(m_bodyAt);
    m_figure.bodyAt.y += raise;
    m_figure.ground = p.lift;
    m_figure.palm = place(m_palm);
    m_figure.palm.y += raise;
    m_figure.palmRound = m_palmRound;
    m_figure.palmSeen = m_palmSeen;
    const V3 out = m_figure.palm - m_figure.bodyAt;
    m_figure.palmTurn = std::atan2(out.y, out.x);
}

void Maker::toy()
{
    if (m_pose.toy != Toy::Favorite || m_pose.toySeen <= 0.01F)
    {
        return;
    }
    const float size = m_pose.toySeen;
    const V3 middle{m_pose.toyX, m_pose.toyY, 17.0F};
    m_figure.turned = m_pose.toySpin;
    const float c = std::cos(m_pose.toySpin);
    const float s = std::sin(m_pose.toySpin);
    const auto around = [&](float x, float y) {
        return middle + V3{((x * c) + (y * s)) * size, ((y * c) - (x * s)) * size, 0.0F};
    };
    switch (m_look.kind)
    {
    case Kind::Cat:
        add(middle, middle, 8.2F * size, 8.2F * size, tone(m_look.scarf), kToy);
        break;
    case Kind::Dog:
        add(middle, middle, 6.6F * size, 6.6F * size, tone(0xCFE455), kToy);
        break;
    case Kind::Rabbit:
        add(around(-6.0F, 0.0F), around(8.5F, 0.0F), 4.3F * size, 1.1F * size, tone(0xF58A3C), kToy);
        for (const float side : {-2.6F, 0.0F, 2.6F})
        {
            add(around(-8.5F, side * 0.3F), around(-15.0F, side * 1.5F), 1.5F * size, 1.1F * size,
                tone(0x62B04A), kToy);
        }
        break;
    case Kind::Brasa: // a coal
        add(middle, middle, 6.4F * size, 6.4F * size, mix(tone(0xFF6A2A), m_colors.inner, 0.35F), kToy);
        break;
    case Kind::Mare: // a bubble
        add(middle, middle, 8.0F * size, 8.0F * size, mix(m_colors.inner, Tone{1.0F, 1.0F, 1.0F}, 0.35F), kToy);
        break;
    case Kind::Broto: // a seed with a leaf
        add(around(0.0F, -2.0F), around(0.0F, 2.5F), 5.4F * size, 3.2F * size, tone(0x9C6B3E), kToy);
        add(around(0.5F, 5.0F), around(6.5F, 9.0F), 1.2F * size, 2.6F * size, m_colors.inner, kToy);
        break;
    case Kind::Faisca: // a small star
        for (int i = 0; i < 5; ++i)
        {
            const float turn = static_cast<float>(i) * 2.0F * kPi / 5.0F;
            add(middle, around(std::sin(turn) * 8.0F, std::cos(turn) * 8.0F), 3.8F * size, 1.2F * size,
                m_colors.inner, kToy);
        }
        break;
    case Kind::Hamster:
        add(around(-2.6F, 0.0F), around(4.6F, 0.0F), 3.6F * size, 0.9F * size, tone(0x4B4146), kToy);
        break;
    }
}

} // namespace

std::string_view idOf(Kind kind) noexcept
{
    constexpr std::array<std::string_view, kKinds> kIds = {"cat",   "dog",  "rabbit", "hamster",
                                                          "brasa", "mare", "broto",  "faisca"};
    return kIds[static_cast<std::size_t>(kind)];
}

std::optional<Kind> kindOf(std::string_view id) noexcept
{
    for (std::size_t i = 0; i < kKinds; ++i)
    {
        if (idOf(static_cast<Kind>(i)) == id)
        {
            return static_cast<Kind>(i);
        }
    }
    return std::nullopt;
}

std::span<const Coat> coatsOf(Kind kind) noexcept
{
    switch (kind)
    {
    case Kind::Dog:
        return kDogNames;
    case Kind::Rabbit:
        return kRabbitNames;
    case Kind::Hamster:
        return kHamsterNames;
    case Kind::Brasa:
        return kBrasaNames;
    case Kind::Mare:
        return kMareNames;
    case Kind::Broto:
        return kBrotoNames;
    case Kind::Faisca:
        return kFaiscaNames;
    case Kind::Cat:
        break;
    }
    return kCatNames;
}

namespace
{

// What the parts near a pixel say of it, summed up by how close to us each one is.
struct Cell
{
    float weight = 0.0F;
    V3 normal;
    float tinted = 0.0F; // the same, of its color: the closest part's alone
    Tone color;
    float apart = 0.0F; // how far from its edge, melted the same way
    std::array<float, kGroups> groups{};
};

struct Pixel // color times how much of it there is
{
    Tone color;
    float seen = 0.0F;

    void over(Tone with, float much) noexcept
    {
        const float a = std::clamp(much, 0.0F, 1.0F);
        color = color * (1.0F - a) + with * a;
        seen = (seen * (1.0F - a)) + a;
    }
};

constexpr float kMelt = 0.62F;    // one body, not a heap of balls
constexpr float kTintMelt = 2.3F; // its colors meet in a line
constexpr float kEdgeMelt = 0.85F;
constexpr float kOutline = 2.6F; // units
const V3 kLight = normal({-0.42F, 0.76F, 0.50F});
const V3 kShine = normal(kLight + V3{0.0F, 0.0F, 1.0F});

class Canvas
{
public:
    Canvas(const Look& look, const Pose& pose, float scale, int width, int height)
        : m_look(look)
        , m_pose(pose)
        , m_colors(colorsOf(look))
        , m_build(kBuilds[static_cast<std::size_t>(look.kind)])
        , m_scale(scale)
        , m_width(width)
        , m_height(height)
        , m_cells(static_cast<std::size_t>(width) * static_cast<std::size_t>(height))
        , m_pixels(m_cells.size())
    {
    }

    void shadow();
    void wheel(bool front);
    void figure(const Figure& figure);
    void eyes(const Figure& figure);
    void mouth(const Figure& figure);
    void whiskers(const Figure& figure);
    void pads(const Figure& figure);
    void mark(const Mark& mark);
    void into(Picture& picture) const;

private:
    [[nodiscard]] float unitX(int x) const noexcept
    {
        return ((static_cast<float>(x) + 0.5F) / m_scale) - kFeetX;
    }
    [[nodiscard]] float unitY(int y) const noexcept
    {
        return kFeetY - ((static_cast<float>(y) + 0.5F) / m_scale);
    }
    // `paint(x, y, pixel, cell)` for each pixel within `far` of (x, y), in units.
    template <class Paint>
    void around(float x, float y, float farX, float farY, const Paint& paint)
    {
        const int left = std::max(0, static_cast<int>(std::floor((x - farX + kFeetX) * m_scale)));
        const int right = std::min(m_width, static_cast<int>(std::ceil((x + farX + kFeetX) * m_scale)) + 1);
        const int top = std::max(0, static_cast<int>(std::floor((kFeetY - y - farY) * m_scale)));
        const int bottom = std::min(m_height, static_cast<int>(std::ceil((kFeetY - y + farY) * m_scale)) + 1);
        for (int py = top; py < bottom; ++py)
        {
            for (int px = left; px < right; ++px)
            {
                const std::size_t i = (static_cast<std::size_t>(py) * static_cast<std::size_t>(m_width)) +
                                      static_cast<std::size_t>(px);
                paint(unitX(px), unitY(py), m_pixels[i], m_cells[i]);
            }
        }
    }
    // How much of a pixel is inside, `apart` units from the edge (inside: negative).
    [[nodiscard]] float inside(float apart) const noexcept
    {
        return std::clamp(0.5F - (apart * m_scale), 0.0F, 1.0F);
    }
    void melt(const Part& part);
    [[nodiscard]] Tone lit(V3 n, Tone color, float edge) const noexcept;
    [[nodiscard]] static Tone marked(const Figure& figure, V3 at, const Cell& cell, Tone color) noexcept;

    // A place on its face, flat: `u` to its right (our left, as it looks at us) and `v` up, in units.
    struct Spot
    {
        V3 at;
        V3 r;
        V3 u;
        V3 n;
    };
    [[nodiscard]] static Spot spot(const Figure& figure, float side, float up, float out = 1.0F);
    template <class Paint>
    void on(const Spot& spot, float far, const Paint& paint);

    const Look& m_look;
    const Pose& m_pose;
    const Colors& m_colors;
    const Build& m_build;
    float m_scale;
    int m_width;
    int m_height;
    std::vector<Cell> m_cells;
    std::vector<Pixel> m_pixels;
};

void Canvas::melt(const Part& part)
{
    constexpr float kNear = 6.5F;
    const float left = std::min(part.a.x - part.ra, part.b.x - part.rb) - kNear;
    const float right = std::max(part.a.x + part.ra, part.b.x + part.rb) + kNear;
    const float low = std::min(part.a.y - part.ra, part.b.y - part.rb) - kNear;
    const float high = std::max(part.a.y + part.ra, part.b.y + part.rb) + kNear;
    const float lx = part.b.x - part.a.x;
    const float ly = part.b.y - part.a.y;
    const float dz = part.b.z - part.a.z;
    const float dr = part.rb - part.ra;
    const float flat = (lx * lx) + (ly * ly);
    const float ea = (dr * dr) - flat;
    const float ee = ea - (dz * dz);
    const bool single = flat < 1e-4F && std::abs(dz) < 1e-3F;
    const bool swallowed = flat <= (dr * dr) + 1e-4F; // seen from its end: one ball hides the other
    const float lengthLeft = std::sqrt(std::max(flat - (dr * dr), 0.0F));
    around((left + right) * 0.5F, (low + high) * 0.5F, (right - left) * 0.5F, (high - low) * 0.5F,
           [&](float x, float y, Pixel&, Cell& cell) {
               const float px = x - part.a.x;
               const float py = y - part.a.y;
               const auto ball = [&](float t, float& height, V3& n) {
                   const float cx = px - (lx * t);
                   const float cy = py - (ly * t);
                   const float r = part.ra + (dr * t);
                   const float q = (r * r) - (cx * cx) - (cy * cy);
                   const float deep = std::sqrt(std::abs(q));
                   height = part.a.z + (dz * t) + (q >= 0.0F ? deep : -deep);
                   n = V3{cx, cy, q >= 0.0F ? deep : 0.0F};
               };
               float t = 0.0F;
               float height = 0.0F;
               V3 n;
               if (single)
               {
                   ball(0.0F, height, n);
               }
               else if (ea > -1e-3F)
               {
                   float other = 0.0F;
                   V3 otherWay;
                   ball(0.0F, height, n);
                   ball(1.0F, other, otherWay);
                   if (other > height)
                   {
                       height = other;
                       n = otherWay;
                       t = 1.0F;
                   }
               }
               else
               {
                   const float eb = 2.0F * ((part.ra * dr) + (px * lx) + (py * ly));
                   const float ec = (part.ra * part.ra) - (px * px) - (py * py);
                   const float inner = ((4.0F * ea * ec) - (eb * eb)) / ee;
                   t = std::clamp((-eb - (dz * std::sqrt(std::max(inner, 0.0F)))) / (2.0F * ea), 0.0F, 1.0F);
                   ball(t, height, n);
               }
               // The edge, as it is seen: two circles and what is between them.
               float apart = 0.0F;
               if (single || swallowed)
               {
                   apart = std::min(std::sqrt((px * px) + (py * py)) - part.ra,
                                    std::sqrt(((px - lx) * (px - lx)) + ((py - ly) * (py - ly))) - part.rb);
               }
               else
               {
                   const float qx = std::abs((px * ly) - (py * lx)) / flat;
                   const float qy = ((px * lx) + (py * ly)) / flat;
                   const float k = (lengthLeft * qy) - (-dr * qx);
                   const float m = (lengthLeft * qx) + (-dr * qy);
                   const float square = (qx * qx) + (qy * qy);
                   apart = k < 0.0F         ? std::sqrt(flat * square) - part.ra
                           : k > lengthLeft ? std::sqrt(flat * (square + 1.0F - (2.0F * qy))) - part.rb
                                            : m - part.ra;
               }
               if (apart > kNear)
               {
                   return;
               }
               const float weight = quickExp(kMelt * height);
               // (Past its edge its color gives way at once: what is near to us does not stain what is behind.)
               const float tint = quickExp(kTintMelt * (height - 18.0F - (3.2F * std::max(apart, 0.0F))));
               const float colored = smooth(part.turn - 0.05F, part.turn + 0.05F, t);
               cell.weight += weight;
               cell.normal = cell.normal + normal(n) * weight;
               cell.tinted += tint;
               cell.color = cell.color + mix(part.ca, part.cb, colored) * tint;
               cell.apart += part.edge * quickExp(-kEdgeMelt * apart);
               cell.groups[part.group] += tint;
           });
}

Tone Canvas::lit(V3 n, Tone color, float edge) const noexcept
{
    // Clean, as a sticker is: its own color nearly everywhere, one soft shade below it, one soft light above.
    const float facing = (dot(n, kLight) * 0.5F) + 0.5F;
    const float light = smooth(0.16F, 0.60F, facing);
    const Tone dim{color.x * 0.66F, color.y * 0.61F, color.z * 0.72F}; // its own shade, a little cold
    Tone out = mix(dim, color, light);
    const float dark = 1.0F - std::min(1.0F, (color.x + color.y + color.z) * 1.6F);
    const float above = smooth(0.70F, 1.0F, facing);
    out = out + (color * 0.10F + Tone{0.030F, 0.029F, 0.034F} * (1.0F + (1.4F * dark))) * above;
    return out * (1.0F - (0.24F * edge));
}

Tone Canvas::marked(const Figure& figure, V3 at, const Cell& cell, Tone color) noexcept
{
    // By where it is on the head or on the body, seen from their middle: what is melted into them bends no
    // edge.
    const V3 onHead = figure.head.in(at - figure.headAt);
    const V3 headWay =
        normal({onHead.x / figure.headWide, onHead.y / figure.headRound, onHead.z / figure.headRound});
    const V3 onBody = figure.body.in(at - figure.bodyAt);
    const V3 bodyWay =
        normal({onBody.x / figure.bodyRound, onBody.y / figure.bodyLong, onBody.z / figure.bodyRound});
    const float head = (cell.groups[kHead] + cell.groups[kSnout]) / cell.tinted;
    const float body = cell.groups[kBody] / cell.tinted;
    for (const Patch& patch : figure.patches)
    {
        const float share = patch.group == kHead ? head : body;
        if (share < 0.02F)
        {
            continue;
        }
        const V3 local = patch.group == kHead ? headWay : bodyWay;
        const float toward = dot(local, patch.to);
        if (toward <= -0.35F)
        {
            continue;
        }
        const float u = dot(local, patch.across) / patch.wide;
        const float v = dot(local, patch.along) / patch.tall;
        const float far = std::sqrt((u * u) + (v * v)) + (toward < 0.0F ? -toward * 2.0F : 0.0F);
        color = mix(color, patch.color, share * smooth(1.0F + patch.soft, 1.0F - patch.soft, far));
    }
    return color;
}

void Canvas::figure(const Figure& figure)
{
    for (const Part& part : figure.parts)
    {
        melt(part);
    }
    const Tone line{1.0F, 1.0F, 1.0F};
    const float ct = std::cos(figure.turned);
    const float st = std::sin(figure.turned);
    for (int y = 0; y < m_height; ++y)
    {
        for (int x = 0; x < m_width; ++x)
        {
            const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width)) +
                                  static_cast<std::size_t>(x);
            Cell& cell = m_cells[i];
            if (cell.apart <= 0.0F)
            {
                continue;
            }
            const float apart = -std::log(cell.apart) / kEdgeMelt;
            const float outer = inside(apart - kOutline);
            if (outer <= 0.0F)
            {
                continue;
            }
            Pixel& pixel = m_pixels[i];
            pixel.over(line, outer);
            const float much = inside(apart);
            if (much <= 0.0F)
            {
                continue;
            }
            const V3 n = normal(cell.normal);
            if (cell.tinted <= 0.0F)
            {
                continue;
            }
            Tone color = cell.color * (1.0F / cell.tinted);
            float alone = 0.0F;
            for (std::size_t g = 0; g < kGroups; ++g)
            {
                // (Its muzzle is the head's: no line between them.)
                const float share = (g == kHead    ? cell.groups[kHead] + cell.groups[kSnout]
                                     : g == kSnout ? 0.0F
                                                   : cell.groups[g]) /
                                    cell.tinted;
                alone += share * share;
            }
            const V3 at{unitX(x), unitY(y), std::log(cell.weight) / kMelt};
            color = marked(figure, at, cell, color);
            const float toy = m_pose.toy == Toy::Favorite ? cell.groups[kToy] / cell.tinted : 0.0F;
            if (toy > 0.3F)
            {
                const float lx = (n.x * ct) - (n.y * st);
                const float ly = (n.x * st) + (n.y * ct);
                if (m_look.kind == Kind::Cat)
                {
                    const bool one = std::sin((2.6F * lx) + (1.7F * n.z)) > 0.15F;
                    const float strand = one ? std::sin(15.0F * ((lx * 0.45F) + (ly * 0.9F)))
                                             : std::sin(15.0F * ((lx * 0.9F) - (ly * 0.42F) + (n.z * 0.3F)));
                    color = color * (1.0F + (0.24F * strand));
                }
                else if (m_look.kind == Kind::Dog)
                {
                    const float seam = std::abs(std::abs(lx) - 0.42F - (0.35F * ly * ly));
                    color = mix(tone(0xFBFCEB), color, smooth(0.05F, 0.13F, seam));
                }
                else if (familyOf(m_look.kind) == Family::Elements)
                {
                    color = color * (1.0F + (0.10F * n.z)); // it has a light of its own
                }
                else if (m_look.kind == Kind::Hamster)
                {
                    color = mix(color, tone(0xEFE6DA), 0.75F * smooth(0.55F, 0.8F, std::sin(9.0F * ly)));
                }
                else
                {
                    color = color * (1.0F - (0.14F * smooth(0.75F, 0.95F, std::sin(unitX(x) * 1.9F * ct))));
                }
            }
            const Tone seen = lit(n, color, 1.0F - alone);
            pixel.over(seen, much);
        }
    }
}

Canvas::Spot Canvas::spot(const Figure& figure, float side, float up, float out)
{
    const V3 way{std::sin(side) * std::cos(up), std::sin(up), std::cos(side) * std::cos(up)};
    Spot spot;
    const V3 local{way.x * figure.headWide * out, way.y * figure.headRound * out,
                   way.z * figure.headRound * out};
    spot.at = figure.headAt + figure.head.out(local);
    spot.n = figure.head.out(
        normal({way.x / figure.headWide, way.y / figure.headRound, way.z / figure.headRound}));
    spot.r = normal(figure.head.r - spot.n * dot(figure.head.r, spot.n));
    spot.u = cross(spot.n, spot.r);
    if (dot(spot.u, figure.head.u) < 0.0F)
    {
        spot.u = spot.u * -1.0F;
    }
    return spot;
}

template <class Paint>
void Canvas::on(const Spot& spot, float far, const Paint& paint)
{
    const float facing = std::abs((spot.r.x * spot.u.y) - (spot.r.y * spot.u.x));
    if (spot.n.z < 0.10F || facing < 0.08F)
    {
        return;
    }
    const float there = smooth(0.10F, 0.30F, spot.n.z);
    const float one = 1.0F / ((spot.r.x * spot.u.y) - (spot.r.y * spot.u.x));
    around(spot.at.x, spot.at.y, far, far, [&](float x, float y, Pixel& pixel, const Cell& cell) {
        if (cell.tinted <= 0.0F)
        {
            return;
        }
        const float head = (cell.groups[kHead] + cell.groups[kSnout]) / cell.tinted;
        if (head < 0.05F)
        {
            return;
        }
        const float qx = x - spot.at.x;
        const float qy = y - spot.at.y;
        const float u = ((qx * spot.u.y) - (qy * spot.u.x)) * one;
        const float v = ((spot.r.x * qy) - (spot.r.y * qx)) * one;
        paint(u, v, pixel, there * smooth(0.35F, 0.65F, head));
    });
}

void Canvas::eyes(const Figure& figure)
{
    const Build& b = m_build;
    const Pose& p = m_pose;
    const float grown = figure.headRound / b.head;
    const float wide = b.eyeWide * grown;
    const float tall = b.eyeTall * grown;
    const Tone dark = tone(0x1D1522);
    const bool night = m_colors.coat.x + m_colors.coat.y + m_colors.coat.z < 0.25F;
    const Tone stroke = night ? tone(0xA79DB8) : dark; // what is drawn on the coat itself
    const float open = std::clamp(p.eyes, 0.0F, 1.0F) * (1.0F - smooth(0.4F, 0.7F, p.smile));
    const float high =
        b.eyeTall * grown * mix(0.45F, 1.0F, smooth(0.45F, 0.95F, open)); // a blink presses it flat
    for (const float side : {-1.0F, 1.0F})
    {
        const Spot at = spot(figure, side * b.eyeOut, b.eyeUp);
        on(at, tall + 2.0F, [&](float u, float v, Pixel& pixel, float there) {
            if (p.dizzy > 0.5F)
            {
                const float r = std::sqrt((u * u) + (v * v));
                const float turn = std::atan2(v, u) * side;
                const float ring =
                    std::abs(std::remainder((r * 2.6F) - turn - (p.spin * 3.0F), 2.0F * kPi)) / 2.6F;
                pixel.over(stroke, there * inside(ring - 0.42F) * inside(r - (tall * 0.95F)));
                return;
            }
            if (open < 0.55F)
            {
                // Closed: a smile is an arch, sleep hangs.
                const bool glad = p.smile > 0.5F;
                const float reach = wide * 0.86F;
                const float bend = u / reach;
                const float line = glad ? 1.6F - (bend * bend * 2.9F) : -1.2F + (bend * bend * 1.7F);
                const float slope = (glad ? -5.8F : 3.4F) * bend / reach;
                const float apart = std::max((std::abs(v - line) / std::sqrt(1.0F + (slope * slope))) - 0.62F,
                                             std::abs(u) - reach);
                pixel.over(stroke, there * inside(apart));
                return;
            }
            const float e = std::sqrt(((u * u) / (wide * wide)) + ((v * v) / (high * high)));
            const float seen = there * inside((e - 1.0F) * std::min(wide, high));
            if (seen <= 0.0F)
            {
                return;
            }
            pixel.over(dark, seen);
            const bool cat = m_look.kind == Kind::Cat || m_look.kind == Kind::Brasa || m_look.kind == Kind::Faisca;
            if (cat)
            {
                const float iris = inside((e / 0.90F - 1.0F) * wide);
                pixel.over(mix(m_colors.iris, m_colors.irisDark, 0.55F * smooth(-0.2F, 0.9F, v / high)),
                           seen * iris);
            }
            const float px = u - (p.lookX * wide * 0.24F);
            const float py = v - (p.lookY * high * 0.20F);
            const float pw = wide * mix(0.20F, 0.70F, p.pupils);
            const float pt = high * mix(0.62F, 0.76F, p.pupils);
            const float pupil = std::sqrt(((px * px) / (pw * pw)) + ((py * py) / (pt * pt)));
            if (cat)
            {
                pixel.over(dark, seen * inside((pupil - 1.0F) * std::min(pw, pt)));
            }
            const auto shine = [&](float x, float y, float r, float much) {
                const float dx = u - (x * wide) - (p.lookX * 0.4F);
                const float dy = (v - (y * high) - (p.lookY * 0.4F)) * (tall / high);
                pixel.over({1.0F, 1.0F, 1.0F},
                           seen * much * inside(std::sqrt((dx * dx) + (dy * dy)) - (r * wide)));
            };
            shine(0.30F, 0.40F, 0.32F, 1.0F); // the light is on our left, its right
            shine(-0.30F, -0.42F, 0.14F, 0.9F);
        });
        if (p.blush > 0.01F)
        {
            const Spot cheek = spot(figure, side * (b.eyeOut + 0.36F), b.eyeUp - 0.42F);
            on(cheek, 5.5F, [&](float u, float v, Pixel& pixel, float there) {
                const float e = std::sqrt((u * u / 12.5F) + (v * v / 5.0F));
                pixel.over(tone(0xFF7F92), there * p.blush * 0.62F * smooth(1.25F, 0.35F, e));
            });
        }
    }
}

void Canvas::mouth(const Figure& figure)
{
    const Pose& p = m_pose;
    const bool dog = m_look.kind == Kind::Dog || m_look.kind == Kind::Brasa || m_look.kind == Kind::Mare ||
                     m_look.kind == Kind::Broto; // what has a muzzle
    const float grown = figure.headRound / m_build.head;
    const Tone line =
        m_colors.coat.x + m_colors.coat.y + m_colors.coat.z < 0.25F ? tone(0x8E84A0) : tone(0x4A2E33);
    // The nose. The dog's is at the end of its muzzle, and seen from the side too.
    struct Nose
    {
        float up;
        float out;
        float wide;
        float tall;
    };
    const Nose nose = [&]() -> Nose {
        switch (m_look.kind)
        {
        case Kind::Dog:
            return {-0.08F, 1.50F, 3.1F, 2.4F};
        case Kind::Brasa:
            return {-0.14F, 1.54F, 2.3F, 1.8F};
        case Kind::Mare:
            return {0.16F, 1.74F, 4.6F, 1.7F};
        case Kind::Broto:
            return {-0.26F, 1.66F, 1.9F, 1.5F};
        case Kind::Faisca:
            return {-0.20F, 1.14F, 1.7F, 1.1F};
        case Kind::Hamster:
            return {-0.17F, 1.13F, 1.8F, 1.45F};
        case Kind::Cat:
            return {-0.21F, 1.12F, 2.1F, 1.45F};
        case Kind::Rabbit:
            break;
        }
        return {-0.21F, 1.12F, 1.8F, 1.45F};
    }();
    {
        const V3 local{0.0F, nose.up * figure.headRound, nose.out * figure.headRound};
        const V3 at = figure.headAt + figure.head.out(local);
        const float wide = nose.wide * grown;
        const float tall = nose.tall * grown;
        const float facing = figure.head.f.z;
        if (facing > (dog ? -0.5F : 0.0F))
        {
            const float narrow = dog ? std::max(std::abs(facing), 0.72F) : std::max(facing, 0.35F);
            const float sr = figure.head.r.y;
            const float cr = std::sqrt(std::max(1.0F - (sr * sr), 0.2F));
            around(
                at.x, at.y, wide + 1.5F, wide + 1.5F, [&](float x, float y, Pixel& pixel, const Cell& cell) {
                    if (cell.tinted <= 0.0F || cell.groups[kHead] + cell.groups[kSnout] < cell.tinted * 0.4F)
                    {
                        return;
                    }
                    const float qx = (((x - at.x) * cr) + ((y - at.y) * sr)) / narrow;
                    const float qy = ((y - at.y) * cr) - ((x - at.x) * sr);
                    const float w = wide * (1.0F + (0.22F * qy / tall)); // wider above
                    const float e = std::sqrt((qx * qx / (w * w)) + (qy * qy / (tall * tall)));
                    const float there = dog ? smooth(-0.5F, -0.2F, facing) : smooth(0.0F, 0.2F, facing);
                    if (m_look.kind == Kind::Mare)
                    {
                        // Two nostrils, far apart.
                        const float nx = (std::abs(qx) - (wide * 0.62F)) / (wide * 0.30F);
                        const float ny = (qy + (std::abs(qx) * 0.12F)) / (tall * 0.72F);
                        pixel.over(m_colors.nose, there * inside((std::sqrt((nx * nx) + (ny * ny)) - 1.0F) * tall * 0.7F));
                        return;
                    }
                    pixel.over(m_colors.nose, there * inside((e - 1.0F) * tall));
                    const float dx = qx + (wide * 0.32F);
                    const float dy = qy - (tall * 0.38F);
                    pixel.over({1.0F, 1.0F, 1.0F},
                               there * 0.65F *
                                   inside(std::sqrt((dx * dx) + (dy * dy * 1.8F)) - (tall * 0.27F)));
                });
        }
    }
    const bool thin = m_look.kind == Kind::Brasa || m_look.kind == Kind::Broto;
    Spot at = m_look.kind == Kind::Mare ? spot(figure, 0.0F, -0.30F, 1.66F)
              : thin                    ? spot(figure, 0.0F, -0.46F, 1.36F)
                                        : spot(figure, 0.0F, dog ? -0.46F : -0.30F, dog ? 1.42F : 1.08F);
    at.n = figure.head.f; // flat to its front
    at.r = figure.head.r;
    at.u = figure.head.u;
    const float reach = (thin ? 2.6F : dog ? 4.4F : m_look.kind == Kind::Cat ? 3.2F : 2.4F) * grown;
    on(at, reach + 6.0F, [&](float u, float v, Pixel& pixel, float there) {
        const float out = std::abs(u) / reach;
        const float smile = -1.25F * grown * std::sin(std::min(out, 1.0F) * kPi * 0.86F);
        if (p.mouth > 0.05F)
        {
            const float w = reach * (0.52F + (0.12F * p.mouth));
            const float h = (1.2F + (3.4F * p.mouth)) * grown;
            const float my = v + (0.8F * grown) + (h * 0.72F);
            const float e = std::sqrt((u * u / (w * w)) + (my * my / (h * h)));
            const float hole = inside((e - 1.0F) * std::min(w, h)) * inside(v + (0.4F * grown));
            pixel.over(tone(0x7A2836), there * hole);
            const float ty = my + (h * 0.55F);
            const float tongue = std::sqrt((u * u / (w * w * 0.6F)) + (ty * ty / (h * h * 0.36F)));
            pixel.over(tone(0xF2808E), there * hole * inside((tongue - 1.0F) * w * 0.6F));
        }
        if (p.tongue > 0.05F)
        {
            const float h = 5.2F * p.tongue * grown;
            const float w = 1.9F * grown;
            const float ty = std::clamp(v, -h - (1.0F * grown), -1.0F * grown);
            const float apart = std::sqrt((u * u) + ((v - ty) * (v - ty))) - w;
            pixel.over(tone(0xF27C8C), there * inside(apart) * inside(v + 0.6F));
            pixel.over(tone(0xC9566A),
                       there * 0.6F * inside(std::max(std::abs(u) - 0.22F, apart)) * inside(v + 1.2F));
        }
        const float stroke = std::max(std::abs(v - smile) - 0.42F, std::abs(u) - reach);
        pixel.over(line, there * 0.85F * inside(stroke));
        if (!dog)
        {
            const float down =
                std::max(std::abs(u) - 0.36F, std::abs(v - 0.7F) - 0.9F); // from the nose to it
            pixel.over(line, there * 0.7F * inside(down));
        }
    });
}

void Canvas::whiskers(const Figure& figure)
{
    if ((m_look.kind != Kind::Cat && m_look.kind != Kind::Hamster) || m_pose.ball > 0.3F)
    {
        return;
    }
    const float grown = figure.headRound / m_build.head;
    const bool night = m_colors.coat.x + m_colors.coat.y + m_colors.coat.z < 0.25F;
    const Tone color = night ? tone(0xD8D0E4) : tone(0xFFFFFF);
    const Tone under = night ? tone(0x1B1822) : tone(0x6B4A46);
    for (const float side : {-1.0F, 1.0F})
    {
        const Spot root = spot(figure, side * 0.62F, -0.36F, 1.02F);
        if (root.n.z < 0.12F)
        {
            continue;
        }
        const float seen = smooth(0.12F, 0.4F, root.n.z);
        for (int i = -1; i <= 1; i += 2)
        {
            const float rise = (static_cast<float>(i) * 0.17F) + 0.04F;
            const V3 way = normal(figure.head.r * side + figure.head.u * rise + figure.head.f * 0.1F);
            const float length = 10.5F * grown;
            const float ex = way.x * length;
            const float ey = way.y * length;
            const float from = static_cast<float>(i) * 1.1F * grown;
            around(root.at.x + (ex * 0.5F), root.at.y + from + (ey * 0.5F), (std::abs(ex) * 0.5F) + 2.0F,
                   (std::abs(ey) * 0.5F) + 3.0F, [&](float x, float y, Pixel& pixel, const Cell&) {
                       const float px = x - root.at.x;
                       const float py = y - root.at.y - from;
                       const float t = std::clamp(((px * ex) + (py * ey)) / std::max((ex * ex) + (ey * ey), 0.01F), 0.0F, 1.0F);
                       const float droop = -1.5F * t * t * grown;
                       const float dx = px - (ex * t);
                       const float dy = py - (ey * t) - droop;
                       const float apart = std::sqrt((dx * dx) + (dy * dy)) - (0.42F * (1.0F - (0.7F * t)));
                       pixel.over(under, seen * 0.28F * inside(apart - 0.35F));
                       pixel.over(color, seen * 0.95F * inside(apart));
                   });
        }
    }
}

void Canvas::pads(const Figure& figure)
{
    if (figure.palmSeen < 0.5F || m_look.kind == Kind::Rabbit || m_look.kind == Kind::Brasa)
    {
        return;
    }
    // Its palm is on the glass, on our side of it: one large pad and the toes', towards where it reaches.
    const float r = figure.palmRound;
    const float seen = smooth(0.5F, 0.95F, figure.palmSeen);
    const Tone color = mix(m_colors.inner, tone(0xFF8FA0), 0.45F);
    const float c = std::cos(figure.palmTurn);
    const float s = std::sin(figure.palmTurn);
    around(figure.palm.x, figure.palm.y, r, r, [&](float x, float y, Pixel& pixel, const Cell& cell) {
        if (cell.tinted <= 0.0F || cell.groups[kLimb] < cell.tinted * 0.5F)
        {
            return;
        }
        const float qx = x - figure.palm.x;
        const float qy = y - figure.palm.y;
        const float u = ((qx * c) + (qy * s)) / r; // towards its toes
        const float v = ((qy * c) - (qx * s)) / r;
        const float bean = std::sqrt(((u + 0.24F) * (u + 0.24F) * 1.5F) + (v * v)) - 0.36F;
        float all = bean;
        for (const float toe : {-0.95F, 0.0F, 0.95F})
        {
            const float tx = (std::cos(toe) * 0.60F) - 0.10F;
            const float ty = std::sin(toe) * 0.62F;
            all = std::min(all, std::sqrt(((u - tx) * (u - tx)) + ((v - ty) * (v - ty))) - 0.165F);
        }
        pixel.over(color, seen * inside(all * r));
    });
}

void Canvas::shadow()
{
    const float away = std::clamp(m_pose.lift / 46.0F, 0.0F, 1.0F);
    const float wide = mix(mix(21.0F, 26.0F, std::max(m_pose.lie, 1.0F - m_pose.sit)), 13.0F, away) *
                       (m_look.kind == Kind::Hamster ? 0.92F : 1.0F);
    const float tall = wide * 0.27F;
    around(0.0F, 0.5F, wide * 1.5F, tall * 1.6F, [&](float x, float y, Pixel& pixel, const Cell&) {
        const float e = std::sqrt((x * x / (wide * wide)) + ((y - 0.5F) * (y - 0.5F) / (tall * tall)));
        pixel.over(tone(0x1A1430), mix(0.15F, 0.07F, away) * smooth(1.08F, 0.90F, e));
    });
}

void Canvas::wheel(bool front)
{
    if (m_pose.toy != Toy::Wheel || m_pose.toySeen <= 0.01F)
    {
        return;
    }
    const float seen = m_pose.toySeen;
    const float round = 37.0F;
    const float cy = round + 2.0F;
    const Tone rim = mix(tone(m_look.scarf), Tone{1.0F, 1.0F, 1.0F}, 0.12F);
    around(0.0F, cy, round + 6.0F, round + 6.0F, [&](float x, float y, Pixel& pixel, const Cell&) {
        const float dy = y - cy;
        const float r = std::sqrt((x * x) + (dy * dy));
        const float turn = std::atan2(dy, x) + m_pose.toySpin;
        const float ring = std::abs(r - round) - 2.6F;
        if (front)
        {
            // The near edge of its track, under the feet.
            const float near = std::max(ring + 1.5F, dy + (round * 0.80F));
            pixel.over(rim * 0.80F, seen * inside(near));
            return;
        }
        pixel.over(Tone{1.0F, 1.0F, 1.0F}, seen * inside(ring - 1.3F));
        const float spoke = std::abs(std::remainder(turn, 2.0F * kPi / 7.0F)) * r;
        pixel.over(mix(rim, Tone{1.0F, 1.0F, 1.0F}, 0.45F),
                   seen * 0.9F * inside(std::max(spoke - 0.75F, r - round)));
        pixel.over(rim * (0.92F + (0.10F * dy / round)), seen * inside(ring));
        const float rung = std::abs(std::remainder(turn, 2.0F * kPi / 28.0F)) * r;
        pixel.over(rim * 0.62F, seen * inside(std::max(rung - 0.5F, ring + 0.7F)));
        pixel.over(rim * 0.7F, seen * inside(r - 3.4F));
    });
}

void Canvas::mark(const Mark& mark)
{
    if (mark.seen <= 0.01F || mark.size <= 0.1F)
    {
        return;
    }
    const float c = std::cos(mark.turn);
    const float s = std::sin(mark.turn);
    const float size = mark.size;
    const auto shape = [&](float x, float y) -> float {
        switch (mark.shape)
        {
        case Mark::Shape::Heart: {
            const float ax = std::abs(x);
            const float ay = y + 0.55F;
            if (ax + ay > 1.0F)
            {
                return std::sqrt(((ax - 0.25F) * (ax - 0.25F)) + ((ay - 0.75F) * (ay - 0.75F))) - 0.3535F;
            }
            const float along = 0.5F * std::max(ax + ay, 0.0F);
            const float d =
                std::sqrt(std::min((ax * ax) + ((ay - 1.0F) * (ay - 1.0F)),
                                   ((ax - along) * (ax - along)) + ((ay - along) * (ay - along))));
            return ax > ay ? d : -d;
        }
        case Mark::Shape::Star: {
            const float r = std::sqrt((x * x) + (y * y));
            const float turn = std::remainder(std::atan2(x, y), 2.0F * kPi / 5.0F);
            return (r * std::cos(turn * 0.62F)) - (0.50F + (0.20F * std::cos(turn * 5.0F)));
        }
        case Mark::Shape::Sleep: {
            const auto stroke = [&](float x0, float y0, float x1, float y1) {
                const float t = std::clamp((((x - x0) * (x1 - x0)) + ((y - y0) * (y1 - y0))) /
                                               (((x1 - x0) * (x1 - x0)) + ((y1 - y0) * (y1 - y0))),
                                           0.0F, 1.0F);
                const float dx = x - x0 - ((x1 - x0) * t);
                const float dy = y - y0 - ((y1 - y0) * t);
                return std::sqrt((dx * dx) + (dy * dy)) - 0.13F;
            };
            return std::min({stroke(-0.45F, 0.5F, 0.45F, 0.5F), stroke(0.45F, 0.5F, -0.45F, -0.5F),
                             stroke(-0.45F, -0.5F, 0.45F, -0.5F)});
        }
        case Mark::Shape::Note: {
            const float hx = x + 0.28F;
            const float hy = y + 0.52F;
            const float ball = std::sqrt((hx * hx) + (hy * hy * 1.7F)) - 0.30F;
            const float stem = std::max(std::abs(x + 0.02F) - 0.07F, std::abs(y - 0.12F) - 0.66F);
            const float flag =
                std::max({std::abs(y - 0.62F + (0.45F * (x + 0.02F))) - 0.17F, -x - 0.02F, x - 0.46F});
            return std::min({ball, stem, flag});
        }
        case Mark::Shape::Drop: {
            const float r = std::sqrt((x * x) + ((y + 0.2F) * (y + 0.2F))) - 0.42F;
            const float tip = std::max((std::abs(x) * 0.90F) + ((y - 0.75F) * 0.44F), -0.15F - y);
            return std::min(r, tip);
        }
        case Mark::Shape::Spark:
            return (std::pow(std::sqrt(std::abs(x)) + std::sqrt(std::abs(y)), 2.0F) - 0.95F) * 0.42F;
        case Mark::Shape::Ring:
            return std::abs(std::sqrt((x * x) + (y * y)) - 0.86F) - 0.07F;
        case Mark::Shape::Dust:
            return std::sqrt((x * x) + (y * y)) - 0.7F;
        case Mark::Shape::Dash: {
            const float t = std::clamp(x, -0.8F, 0.8F);
            return std::sqrt(((x - t) * (x - t)) + (y * y)) - (0.34F - (0.16F * std::abs(t)));
        }
        case Mark::Shape::Ember: {
            const float r = std::sqrt((x * x) + ((y + 0.25F) * (y + 0.25F))) - 0.52F;
            const float tip = std::max((std::abs(x + (0.18F * std::sin(y * 3.0F))) * 0.88F) + ((y - 0.95F) * 0.47F),
                                       -0.2F - y);
            return std::min(r, tip);
        }
        case Mark::Shape::Leaf: {
            const float ax = std::abs(x) + 0.62F;
            return std::max(std::sqrt((ax * ax) + (y * y)) - 1.10F, -1.0F);
        }
        case Mark::Shape::Bolt: {
            const auto stroke = [&](float x0, float y0, float x1, float y1) {
                const float t = std::clamp((((x - x0) * (x1 - x0)) + ((y - y0) * (y1 - y0))) /
                                               (((x1 - x0) * (x1 - x0)) + ((y1 - y0) * (y1 - y0))),
                                           0.0F, 1.0F);
                const float dx = x - x0 - ((x1 - x0) * t);
                const float dy = y - y0 - ((y1 - y0) * t);
                return std::sqrt((dx * dx) + (dy * dy)) - 0.15F;
            };
            return std::min({stroke(0.28F, 0.95F, -0.30F, 0.08F), stroke(-0.30F, 0.08F, 0.30F, 0.08F),
                             stroke(0.30F, 0.08F, -0.28F, -0.95F)});
        }
        case Mark::Shape::Swipe:
            break; // drawn by itself, below
        }
        return 1.0F;
    };
    constexpr std::array<std::uint32_t, 13> kColors = {0xFF5C7A, 0xFFC93C, 0x8E9BFF, 0x7C5CFF, 0x5CB8FF,
                                                       0xFFD966, 0xFFFFFF, 0xE9E2D6, 0xFFFFFF, 0xFFFFFF,
                                                       0xFF8A2B, 0x7CC653, 0xB79CFF};
    const bool own = mark.shape == Mark::Shape::Ring || mark.shape == Mark::Shape::Note ||
                     mark.shape == Mark::Shape::Dash;
    const Tone color = own ? tone(m_look.scarf) : tone(kColors[static_cast<std::size_t>(mark.shape)]);
    if (mark.shape == Mark::Shape::Swipe)
    {
        // Three streaks through the air, from above and behind down to the tip: where its claws were.
        const float way = mark.turn < 0.0F ? -1.0F : 1.0F;
        around(mark.x, mark.y, size * 2.2F, size * 2.2F, [&](float px, float py, Pixel& pixel, const Cell&) {
            const float qx = (px - mark.x) * way / size; // 0 at the tip, growing to where it came from
            const float qy = (py - mark.y) / size;
            for (int i = -1; i <= 1; ++i)
            {
                // Each on a circle of its own.
                const float round = 1.5F + (static_cast<float>(i) * 0.27F);
                const float cx = 1.45F;
                const float cy = -0.35F;
                const float dx = qx - cx;
                const float dy = qy - cy;
                const float turn = std::atan2(dy, -dx); // 0 towards the tip, up as it grows
                const float along = (turn + 0.10F) / 1.25F;
                if (along <= 0.0F || along >= 1.0F)
                {
                    continue;
                }
                const float thick = (i == 0 ? 0.115F : 0.085F) * std::sin(std::min(along * 1.25F, 1.0F) * kPi);
                const float apart = (std::abs(std::sqrt((dx * dx) + (dy * dy)) - round) - thick) * size;
                pixel.over(color, mark.seen * 0.35F * inside(apart - 0.9F) * (1.0F - (along * 0.6F)));
                pixel.over({1.0F, 1.0F, 1.0F}, mark.seen * inside(apart) * (1.0F - (along * 0.5F)));
            }
        });
        return;
    }
    around(mark.x, mark.y, size + 2.5F, size + 2.5F, [&](float px, float py, Pixel& pixel, const Cell&) {
        const float qx = (px - mark.x) / size;
        const float qy = (py - mark.y) / size;
        const float apart = shape((qx * c) + (qy * s), (qy * c) - (qx * s)) * size;
        if (mark.shape == Mark::Shape::Dust)
        {
            pixel.over(color, mark.seen * 0.55F * smooth(1.2F, -1.6F, apart));
            return;
        }
        if (mark.shape != Mark::Shape::Ring)
        {
            pixel.over({1.0F, 1.0F, 1.0F}, mark.seen * inside(apart - (mark.shape == Mark::Shape::Dash ? 0.7F : 1.1F)));
        }
        pixel.over(color, mark.seen * inside(apart));
    });
}

void Canvas::into(Picture& picture) const
{
    picture.width = m_width;
    picture.height = m_height;
    picture.bgra.resize(m_pixels.size());
    for (std::size_t i = 0; i < m_pixels.size(); ++i)
    {
        const Pixel& pixel = m_pixels[i];
        if (pixel.seen <= 0.002F)
        {
            picture.bgra[i] = 0;
            continue;
        }
        const float a = std::min(pixel.seen, 1.0F);
        const auto part = [&](float v) {
            return static_cast<std::uint32_t>((std::sqrt(std::clamp(v / a, 0.0F, 1.0F)) * a * 255.0F) + 0.5F);
        };
        picture.bgra[i] = (static_cast<std::uint32_t>((a * 255.0F) + 0.5F) << 24U) |
                          (part(pixel.color.x) << 16U) | (part(pixel.color.y) << 8U) | part(pixel.color.z);
    }
}

} // namespace

void draw(const Look& look, const Pose& pose, std::span<const Mark> marks, float scale, Picture& into)
{
    const int width = static_cast<int>(std::ceil(kWide * scale));
    const int height = static_cast<int>(std::ceil(kTall * scale));
    if (width <= 0 || height <= 0 || width > 1200 || height > 1200)
    {
        into = {};
        return;
    }
    Maker maker(look, pose);
    const Figure figure = maker.make();
    Canvas canvas(look, pose, scale, width, height);
    canvas.wheel(false);
    canvas.shadow();
    for (const Mark& mark : marks)
    {
        if (mark.shape == Mark::Shape::Dust || mark.shape == Mark::Shape::Ring)
        {
            canvas.mark(mark);
        }
    }
    canvas.figure(figure);
    canvas.eyes(figure);
    canvas.mouth(figure);
    canvas.whiskers(figure);
    canvas.pads(figure);
    canvas.wheel(true);
    for (const Mark& mark : marks)
    {
        if (mark.shape != Mark::Shape::Dust && mark.shape != Mark::Shape::Ring)
        {
            canvas.mark(mark);
        }
    }
    canvas.into(into);
}

} // namespace rmw::bar::buddy
