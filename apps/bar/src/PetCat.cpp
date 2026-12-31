#include "PetCat.hpp"

#include "PetPaint.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

namespace rmw::barapp
{
namespace
{

using domain::Color;

constexpr double kPi = std::numbers::pi;

struct Spot
{
    double x = 0.0;
    double y = 0.0;
};

Spot between(Spot a, Spot b, double share)
{
    return {a.x + ((b.x - a.x) * share), a.y + ((b.y - a.y) * share)};
}

Color blend(const Color& from, const Color& to, double share)
{
    const auto channel = [share](std::uint8_t a, std::uint8_t b) {
        return static_cast<std::uint8_t>(std::lround(a + ((b - a) * share)));
    };
    return {channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b), 255};
}

// ---- fur
// ---------------------------------------------------------------------------------------------------

// A color in the light, as it is, in the shade, and where little light comes.
using Ramp = std::array<Color, 4>;

enum class Pattern : std::uint8_t
{
    Plain,
    Tabby,   // stripes
    Points,  // dark face, ears, feet and tail
    Patches, // of two colors, on white
    Tuxedo,  // white front and feet
};

struct Fur
{
    std::string_view name;
    Pattern pattern;
    Color line;
    Ramp main;
    Ramp mark;  // stripes, points, the first patch
    Ramp other; // the second patch
    Ramp pale;  // the belly and around the mouth
    Color pink;
    Color iris;
};

constexpr Ramp kBlackFur = {{{98, 100, 130}, {56, 56, 76}, {38, 38, 55}, {25, 25, 38}}};
constexpr Ramp kWhiteFur = {{{255, 255, 255}, {243, 241, 249}, {211, 207, 226}, {168, 162, 188}}};

constexpr std::array<Fur, 8> kFurs = {{
    {"orange",
     Pattern::Tabby,
     {74, 34, 22},
     {{{255, 200, 118}, {246, 162, 74}, {214, 120, 50}, {164, 80, 40}}},
     {{{232, 132, 50}, {208, 102, 38}, {172, 78, 32}, {128, 54, 28}}},
     {{{232, 132, 50}, {208, 102, 38}, {172, 78, 32}, {128, 54, 28}}},
     {{{255, 250, 236}, {255, 234, 208}, {238, 202, 170}, {198, 154, 128}}},
     {255, 146, 152},
     {128, 198, 92}},
    {"black",
     Pattern::Plain,
     {12, 12, 19},
     kBlackFur,
     kBlackFur,
     kBlackFur,
     {{{108, 110, 140}, {68, 68, 92}, {48, 48, 68}, {32, 32, 47}}},
     {216, 122, 142},
     {252, 210, 74}},
    {"white",
     Pattern::Plain,
     {98, 90, 116},
     kWhiteFur,
     kWhiteFur,
     kWhiteFur,
     kWhiteFur,
     {255, 162, 182},
     {86, 164, 232}},
    {"gray",
     Pattern::Tabby,
     {38, 42, 54},
     {{{192, 200, 216}, {152, 160, 180}, {114, 122, 144}, {82, 88, 108}}},
     {{{124, 132, 154}, {98, 106, 128}, {76, 82, 102}, {56, 62, 78}}},
     {{{124, 132, 154}, {98, 106, 128}, {76, 82, 102}, {56, 62, 78}}},
     {{{246, 249, 253}, {224, 230, 240}, {186, 194, 210}, {140, 148, 168}}},
     {250, 156, 168},
     {158, 208, 100}},
    {"siamese",
     Pattern::Points,
     {54, 38, 34},
     {{{255, 251, 240}, {245, 232, 211}, {220, 199, 173}, {178, 152, 130}}},
     {{{134, 102, 88}, {102, 74, 64}, {77, 55, 49}, {56, 40, 36}}},
     {{{134, 102, 88}, {102, 74, 64}, {77, 55, 49}, {56, 40, 36}}},
     {{{255, 252, 245}, {250, 241, 226}, {227, 210, 188}, {187, 164, 144}}},
     {226, 152, 152},
     {82, 172, 250}},
    {"calico",
     Pattern::Patches,
     {64, 44, 40},
     {{{255, 255, 255}, {250, 245, 240}, {223, 211, 207}, {180, 164, 166}}},
     {{{255, 188, 106}, {241, 149, 68}, {208, 111, 48}, {158, 78, 40}}},
     {{{100, 92, 106}, {68, 60, 73}, {48, 42, 53}, {34, 30, 39}}},
     {{{255, 255, 255}, {250, 245, 240}, {223, 211, 207}, {180, 164, 166}}},
     {255, 158, 170},
     {134, 194, 98}},
    {"tuxedo",
     Pattern::Tuxedo,
     {12, 12, 19},
     kBlackFur,
     kBlackFur,
     kBlackFur,
     kWhiteFur,
     {248, 160, 176},
     {134, 214, 118}},
    {"tabby",
     Pattern::Tabby,
     {50, 34, 26},
     {{{212, 172, 124}, {177, 135, 92}, {138, 102, 69}, {101, 73, 50}}},
     {{{124, 88, 58}, {92, 63, 42}, {69, 47, 32}, {50, 34, 26}}},
     {{{124, 88, 58}, {92, 63, 42}, {69, 47, 32}, {50, 34, 26}}},
     {{{251, 238, 217}, {234, 213, 184}, {200, 173, 143}, {155, 127, 103}}},
     {241, 152, 152},
     {186, 210, 88}},
}};

const Fur& furOf(std::string_view name) noexcept
{
    const auto known = std::ranges::find(kFurs, name, &Fur::name);
    return known != kFurs.end() ? *known : kFurs.front();
}

// ---- the body
// ----------------------------------------------------------------------------------------------
//
// Lengths are logical pixels; x to where it faces, y down, 0 on the ground.

enum class Form : std::uint8_t
{
    Oval, // `a` its middle, `b` its two radii
    Limb, // from `a` to `b`, as thick as `ra` and `rb`
    Ear,  // `a`, `b` its foot, `c` its tip
};

enum class Where : std::uint8_t
{
    Body,
    Head,
    Ear,
    Leg,
    Tail,
};

struct Part
{
    Form form = Form::Oval;
    Where where = Where::Body;
    Spot a;
    Spot b;
    Spot c;
    double ra = 0.0;
    double rb = 0.0;
    double from = 0.0; // how far along the leg or the tail its two ends are, 0..1
    double to = 0.0;
};

Part oval(Where where, Spot middle, double radiusX, double radiusY, double along = 0.0)
{
    return {.form = Form::Oval,
            .where = where,
            .a = middle,
            .b = {radiusX, radiusY},
            .c = {},
            .ra = 0.0,
            .rb = 0.0,
            .from = along,
            .to = along};
}

Part limb(Where where, Spot a, Spot b, double ra, double rb, double from = 0.0, double to = 0.0)
{
    return {.form = Form::Limb,
            .where = where,
            .a = a,
            .b = b,
            .c = {},
            .ra = ra,
            .rb = rb,
            .from = from,
            .to = to};
}

// How a layer lies on what is behind it.
enum class Edge : std::uint8_t
{
    None,
    Soft, // a shade
    Line,
};

struct Layer
{
    std::vector<Part> parts;
    Edge edge = Edge::Soft;
    int shade = 0; // how many steps darker: the legs of the other side
};

enum class Eyes : std::uint8_t
{
    Open,
    Closed, // asleep, or a blink
    Happy,
    Wide,
};

struct Pose
{
    std::vector<Layer> layers; // from the front to the back
    Spot head;
    double faceX = 0.0; // the face, turned to a side
    double faceY = 0.0;
    double lookX = 0.0; // the eyes in it
    double lookY = 0.0;
    double tilt = 0.0; // one ear higher than the other
    Eyes eyes = Eyes::Open;
    bool tongue = false;
    bool blush = false;
    bool mouthOpen = false;
};

constexpr double kHeadX = 8.5;
constexpr double kHeadY = 6.8;

Layer headOf(const Pose& pose, double twitch = 0.0, double back = 0.0)
{
    const Spot at = pose.head;
    const auto on = [&](double x, double y) {
        // The tilt: what is on the right goes down as what is on the left goes up.
        return Spot{at.x + x, at.y + y + (x * pose.tilt)};
    };
    Layer layer;
    layer.edge = Edge::Line;
    layer.parts.push_back(oval(Where::Head, at, kHeadX, kHeadY));
    layer.parts.push_back(oval(Where::Head, on(-4.9, 2.2), 4.1, 3.7));
    layer.parts.push_back(oval(Where::Head, on(4.9, 2.2), 4.1, 3.7));
    const auto corner = [&](Where where, Spot foot, Spot other, Spot tip, double round) {
        layer.parts.push_back({.form = Form::Ear,
                               .where = where,
                               .a = foot,
                               .b = other,
                               .c = tip,
                               .ra = round,
                               .rb = 0.0,
                               .from = 0.0,
                               .to = 0.0});
    };
    const double turn = pose.faceX * 0.3;
    corner(Where::Ear, on(-7.7 + turn, -1.8), on(-1.7 + turn, -5.9),
           on(-6.3 + turn - back - twitch, -11.2 + back), 0.3);
    corner(Where::Ear, on(1.7 + turn, -5.9), on(7.7 + turn, -1.8), on(6.3 + turn + back, -11.2 + back), 0.3);
    // Fluffy cheeks.
    corner(Where::Head, on(-6.6, 4.6), on(-7.0, 0.6), on(-10.2, 4.0), 0.0);
    corner(Where::Head, on(7.0, 0.6), on(6.6, 4.6), on(10.2, 4.0), 0.0);
    return layer;
}

// The tail through four points, thinner to its tip.
Layer tailOf(Spot a, Spot b, Spot c, Spot d, double thick, Edge edge)
{
    constexpr int kPieces = 9;
    const auto fluff = [](double t) { return 0.8 + (0.38 * std::sin((0.05 + (0.93 * t)) * kPi)); };
    Layer layer;
    layer.edge = edge;
    const auto at = [&](double t) {
        const double u = 1.0 - t;
        return Spot{(u * u * u * a.x) + (3 * u * u * t * b.x) + (3 * u * t * t * c.x) + (t * t * t * d.x),
                    (u * u * u * a.y) + (3 * u * u * t * b.y) + (3 * u * t * t * c.y) + (t * t * t * d.y)};
    };
    for (int i = 0; i < kPieces; ++i)
    {
        const double from = static_cast<double>(i) / kPieces;
        const double to = static_cast<double>(i + 1) / kPieces;
        layer.parts.push_back(
            limb(Where::Tail, at(from), at(to), thick * fluff(from), thick * fluff(to), from, to));
    }
    return layer;
}

// Where a foot is in its step, 0..1, from the middle of it: on the ground it goes back as fast as the cat
// goes on, then it is lifted and brought to the front.
Spot stepOf(double phase, double reach)
{
    constexpr double kDown = 0.6;
    phase -= std::floor(phase);
    if (phase < kDown)
    {
        return {reach * (1.0 - (2.0 * phase / kDown)), 0.0};
    }
    const double part = (phase - kDown) / (1.0 - kDown);
    const double smooth = part * part * (3.0 - (2.0 * part));
    return {reach * ((2.0 * smooth) - 1.0), -3.0 * std::sin(kPi * part)};
}

Layer foreleg(Spot shoulder, Spot foot, double lift, int shade)
{
    const Spot middle = between(shoulder, foot, 0.52);
    const Spot elbow{middle.x - 0.5 - (lift * 0.55), middle.y - (lift * 0.2)};
    Layer layer;
    layer.shade = shade;
    layer.parts.push_back(limb(Where::Leg, shoulder, elbow, 2.7, 2.3, 0.0, 0.5));
    layer.parts.push_back(limb(Where::Leg, elbow, {foot.x, foot.y - 1.9}, 2.2, 1.8, 0.5, 0.9));
    layer.parts.push_back(oval(Where::Leg, {foot.x + 0.7, foot.y - 1.5}, 2.7, 1.6, 1.0));
    return layer;
}

Layer hindleg(Spot hip, Spot foot, double lift, int shade)
{
    const Spot hock{foot.x - 1.9 - (lift * 0.35), foot.y - 4.3 - (lift * 0.15)};
    const Spot knee{hip.x + 1.6 + ((foot.x - hip.x) * 0.35), hip.y + 4.2 - (lift * 0.3)};
    Layer layer;
    layer.shade = shade;
    layer.parts.push_back(oval(Where::Leg, hip, 4.8, 5.4, 0.0));
    layer.parts.push_back(limb(Where::Leg, knee, hock, 2.9, 2.0, 0.3, 0.62));
    layer.parts.push_back(limb(Where::Leg, hock, {foot.x - 0.5, foot.y - 1.8}, 1.9, 1.7, 0.62, 0.9));
    layer.parts.push_back(oval(Where::Leg, {foot.x + 0.6, foot.y - 1.5}, 2.8, 1.6, 1.0));
    return layer;
}

Pose walking(double since)
{
    constexpr int kSteps = 12;
    const int step = static_cast<int>(since / 0.042) % kSteps;
    const double phase = static_cast<double>(step) / kSteps;
    const double turn = phase * 2.0 * kPi;
    const double hop = std::sin((turn * 2.0) + 0.6) * 0.55;
    Pose pose;
    pose.head = {13.6, -22.2 + (std::sin((turn * 2.0) - 0.5) * 0.6)};
    pose.faceX = 1.7;
    pose.layers.push_back(headOf(pose));
    const auto fore = [&](double x, double at, int shade) {
        const Spot foot = stepOf(at, 4.4);
        return foreleg({x, -11.6 + hop}, {x + 0.6 + foot.x, foot.y}, -foot.y, shade);
    };
    const auto hind = [&](double x, double at, int shade) {
        const Spot foot = stepOf(at, 4.4);
        return hindleg({x, -11.2 + hop}, {x + 0.4 + foot.x, foot.y}, -foot.y, shade);
    };
    pose.layers.push_back(fore(6.0, phase + 0.25, 0));
    pose.layers.push_back(hind(-9.6, phase, 0));
    Layer body;
    body.parts.push_back(limb(Where::Body, {-9.0, -13.8 + hop}, {5.6, -14.4 + hop}, 6.0, 6.2, 0.0, 1.0));
    body.parts.push_back(limb(Where::Body, {6.4, -15.4 + hop}, {12.0, -20.0 + hop}, 5.0, 4.6, 1.0, 1.2));
    pose.layers.push_back(std::move(body));
    const double sway = std::sin(turn) * 1.6;
    pose.layers.push_back(tailOf({-13.6, -16.4 + hop}, {-20.5, -16.0 + hop}, {-23.5 + (sway * 0.4), -23.0},
                                 {-19.6 + sway, -30.5 + (std::cos(turn) * 0.8)}, 2.35, Edge::Soft));
    pose.layers.push_back(fore(8.4, phase + 0.75, 1));
    pose.layers.push_back(hind(-6.8, phase + 0.5, 1));
    return pose;
}

// When, sitting, it washes a paw, and when the tip of its tail is restless. Seconds.
constexpr double kWashEvery = 13.0;
constexpr double kWashFrom = 7.0;
constexpr double kWashTo = 10.4;
constexpr double kFlickEvery = 4.6;
constexpr double kFlickFrom = 4.0;

// `happy`: being petted.
Pose sitting(const PetLook& look, bool happy)
{
    // Twelve pictures a second at most: the pixels do not swim.
    const double since = std::floor(look.since * 12.0) / 12.0;
    const double breath = std::sin(since * 2.1) * 0.22;
    Pose pose;
    pose.head = {0.0, -24.6 - (breath * 1.6)};
    pose.lookX = look.lookX;
    pose.lookY = look.lookY;
    pose.faceX = std::round(look.lookX * 1.4) * (look.left ? -1.0 : 1.0);
    pose.faceY = std::round(look.lookY * 0.8);
    pose.eyes = std::fmod(since, 3.7) > 3.5 ? Eyes::Closed : Eyes::Open;
    // After a while it washes a paw.
    const double turn = std::fmod(since, kWashEvery);
    const bool washes = !happy && turn > kWashFrom && turn < kWashTo;
    const double raised = washes ? std::min({(turn - kWashFrom) / 0.35, (kWashTo - turn) / 0.35, 1.0}) : 0.0;
    const double lick = washes ? std::sin(turn * 9.0) : 0.0;
    if (raised > 0.6)
    {
        pose.eyes = Eyes::Closed;
        pose.faceX = 2.0;
        pose.faceY = 1.0;
        pose.tongue = lick > 0.0;
        pose.head.x += 0.8;
        pose.head.y += 0.9 + (lick * 0.35);
    }
    if (happy)
    {
        const double lean = std::sin(since * 5.2);
        pose.eyes = Eyes::Happy;
        pose.blush = true;
        pose.faceX = std::round(lean * 1.2);
        pose.faceY = 0.0;
        pose.head.x = lean * 1.5;
        pose.head.y += 0.4;
        pose.tilt = lean * 0.06;
    }
    const double twitch = std::fmod(since, 5.9) > 5.65 ? 1.2 : 0.0;
    pose.layers.push_back(headOf(pose, twitch));

    if (raised > 0.0)
    {
        // The paw at its mouth.
        const Spot shoulder{3.0, -13.4};
        const Spot foot = between({2.7, -1.5}, {4.6, -18.4 + (lick * 0.7)}, raised);
        const Spot elbow = between({2.8, -7.4}, {8.2, -12.8}, raised);
        Layer arm;
        arm.edge = Edge::Line;
        arm.parts.push_back(limb(Where::Leg, shoulder, elbow, 2.5, 2.3, 0.0, 0.5));
        arm.parts.push_back(limb(Where::Leg, elbow, foot, 2.3, 2.1, 0.5, 0.92));
        arm.parts.push_back(oval(Where::Leg, foot, 2.5, 2.3, 1.0));
        pose.layers.insert(pose.layers.begin(), std::move(arm));
    }
    const auto front = [&](double side) {
        Layer leg;
        leg.parts.push_back(limb(Where::Leg, {side * 2.7, -11.4}, {side * 2.6, -2.2}, 2.4, 2.05, 0.1, 0.9));
        leg.parts.push_back(oval(Where::Leg, {side * 2.9, -1.6}, 2.75, 1.65, 1.0));
        return leg;
    };
    if (raised <= 0.0)
    {
        pose.layers.push_back(front(1.0));
    }
    pose.layers.push_back(front(-1.0));
    for (const double side : {-1.0, 1.0})
    {
        Layer thigh;
        thigh.parts.push_back(oval(Where::Leg, {side * 7.0, -5.4}, 4.3, 4.9, 0.0));
        thigh.parts.push_back(oval(Where::Leg, {side * 7.6, -1.4}, 3.4, 1.5, 1.0));
        pose.layers.push_back(std::move(thigh));
    }
    Layer body;
    body.parts.push_back(oval(Where::Body, {0.0, -7.9}, 9.4, 7.8));
    body.parts.push_back(oval(Where::Body, {0.0, -14.6 - breath}, 6.9 + breath, 7.6));
    pose.layers.push_back(std::move(body));
    // The tail lies beside it, behind it as when it walks; its tip moves.
    const double wave = std::sin(since * 1.9);
    const double flick = std::fmod(since, kFlickEvery) > kFlickFrom ? std::sin(since * 13.0) * 1.6 : 0.0;
    pose.layers.push_back(tailOf({-6.0, -3.2}, {-15.0, -1.0}, {-19.0, -4.0},
                                 {-16.6 - (wave * 1.3) - flick, -13.6 - (wave * 0.7)}, 2.3, Edge::Soft));
    return pose;
}

// Curled up, its head on its paws. First it lies down, from where it sat.
constexpr double kLiesDown = 0.55;

Pose sleeping(double since)
{
    since = since < kLiesDown ? std::floor(since * 20.0) / 20.0 : std::floor(since * 6.0) / 6.0;
    const double breath = std::sin(since * 1.5) * 0.45;
    const double part = std::clamp(since / kLiesDown, 0.0, 1.0);
    const double down = part * part * (3.0 - (2.0 * part));
    const auto go = [down](Spot sat, Spot lies) { return between(sat, lies, down); };
    const auto size = [down](double sat, double lies) { return sat + ((lies - sat) * down); };
    Pose pose;
    pose.head = go({1.0, -22.6}, {6.4, -7.9 - (breath * 0.35)});
    pose.eyes = Eyes::Closed;
    pose.faceY = 1.0;
    pose.tilt = 0.05 * down;
    const double twitch = std::fmod(since, 7.1) > 6.8 ? 1.0 : 0.0;
    pose.layers.push_back(headOf(pose, twitch));
    Layer paw;
    paw.parts.push_back(oval(Where::Leg, go({3.0, -1.5}, {0.6, -1.5}), 3.1, 1.55, 1.0));
    pose.layers.push_back(std::move(paw));
    // The tail comes out from behind it, on the side it always is, and lies around its hip.
    pose.layers.push_back(tailOf(go({-6.0, -3.2}, {-10.6, -5.4}), go({-15.0, -1.0}, {-17.2, -4.6}),
                                 go({-19.0, -4.0}, {-14.6, -0.6}), go({-16.6, -13.6}, {-6.2, -1.9}),
                                 size(2.3, 2.0), Edge::Line));
    Layer thigh;
    thigh.parts.push_back(oval(Where::Leg, go({-7.0, -5.4}, {-6.4, -5.7 - (breath * 0.5)}), size(4.3, 5.0),
                               size(4.9, 5.1 + (breath * 0.4)), 0.0));
    pose.layers.push_back(std::move(thigh));
    Layer body;
    body.parts.push_back(oval(Where::Body, go({0.0, -8.6}, {-2.2, -6.9 - (breath * 0.4)}), size(9.2, 11.2),
                              size(9.0, 6.7 + (breath * 0.6))));
    pose.layers.push_back(std::move(body));
    return pose;
}

Pose falling(double since)
{
    since = std::floor(since * 24.0) / 24.0;
    const double kick = std::sin(since * 21.0);
    Pose pose;
    pose.head = {13.0, -20.6};
    pose.faceX = 1.0;
    pose.eyes = Eyes::Wide;
    pose.mouthOpen = true;
    pose.layers.push_back(headOf(pose, 0.0, 1.8));
    const auto reach = [&](Spot from, Spot to, double at, int shade) {
        const Spot foot{to.x, to.y + (kick * at)};
        Layer leg;
        leg.shade = shade;
        leg.parts.push_back(limb(Where::Leg, from, between(from, foot, 0.55), 2.8, 2.3, 0.0, 0.5));
        leg.parts.push_back(limb(Where::Leg, between(from, foot, 0.55), foot, 2.3, 1.9, 0.5, 0.92));
        leg.parts.push_back(oval(Where::Leg, foot, 2.4, 2.1, 1.0));
        return leg;
    };
    pose.layers.push_back(reach({6.0, -10.4}, {15.6, -4.8}, 1.4, 0));
    pose.layers.push_back(reach({-9.0, -10.0}, {-17.0, -3.4}, -1.4, 0));
    Layer body;
    body.parts.push_back(limb(Where::Body, {-9.0, -12.4}, {5.8, -13.4}, 5.8, 6.0, 0.0, 1.0));
    body.parts.push_back(limb(Where::Body, {6.4, -14.4}, {11.6, -18.6}, 4.9, 4.6, 1.0, 1.2));
    pose.layers.push_back(std::move(body));
    pose.layers.push_back(
        tailOf({-13.0, -15.0}, {-19.0, -18.0}, {-21.5, -25.0}, {-17.6 + kick, -32.0}, 2.9, Edge::Soft));
    pose.layers.push_back(reach({8.4, -10.6}, {18.6, -8.6}, -1.4, 1));
    pose.layers.push_back(reach({-6.8, -10.2}, {-12.6, -2.6}, 1.4, 1));
    return pose;
}

Pose hanging(const PetLook& look)
{
    const double since = std::floor(look.since * 16.0) / 16.0;
    const double swing = std::sin(since * 4.2);
    Pose pose;
    pose.head = {0.0, -27.0};
    pose.eyes = Eyes::Wide;
    pose.lookY = -0.6;
    pose.layers.push_back(headOf(pose, 0.0, 0.9));
    const auto dangle = [&](Spot from, Spot to, double at) {
        const Spot foot{to.x + (swing * at), to.y};
        Layer leg;
        leg.parts.push_back(limb(Where::Leg, from, foot, 2.5, 2.0, 0.1, 0.9));
        leg.parts.push_back(oval(Where::Leg, {foot.x, foot.y + 0.3}, 2.5, 2.1, 1.0));
        return leg;
    };
    pose.layers.push_back(dangle({-4.0, -17.4}, {-5.6, -11.4}, 0.8));
    pose.layers.push_back(dangle({4.0, -17.4}, {5.6, -11.4}, 0.8));
    pose.layers.push_back(dangle({-3.4, -6.4}, {-4.0, -2.4}, 1.3));
    pose.layers.push_back(dangle({3.4, -6.4}, {4.0, -2.4}, 1.3));
    Layer body;
    body.parts.push_back(limb(Where::Body, {0.0, -18.6}, {swing * 0.7, -8.0}, 5.5, 6.1, 0.0, 1.0));
    pose.layers.push_back(std::move(body));
    pose.layers.push_back(tailOf({swing * 0.7, -4.6}, {-8.0, -1.0}, {-13.0 - swing, -4.0},
                                 {-12.6 - (swing * 2.2), -11.0}, 2.2, Edge::Soft));
    return pose;
}

Pose poseOf(const PetLook& look)
{
    switch (look.doing)
    {
    case PetDoing::Walk:
        return walking(look.since);
    case PetDoing::Sleep:
        return sleeping(look.since);
    case PetDoing::Fall:
        return falling(look.since);
    case PetDoing::Held:
        return hanging(look);
    case PetDoing::Loved:
        return sitting(look, true);
    case PetDoing::Sit:
        break;
    }
    return sitting(look, false);
}

// ---- pixels
// ------------------------------------------------------------------------------------------------

// What of the cat is under a pixel.
struct Under
{
    int layer = -1;
    const Part* part = nullptr;
    double inside = 0.0; // how deep in the shape, less than 0
    double nx = 0.0;     // which way its surface looks
    double ny = 0.0;
    double along = 0.0;
};

// How far from the part, near enough; less than 0 inside.
Under measured(const Part& part, Spot p)
{
    Under out;
    out.part = &part;
    switch (part.form)
    {
    case Form::Oval: {
        const double x = (p.x - part.a.x) / part.b.x;
        const double y = (p.y - part.a.y) / part.b.y;
        const double from = std::hypot(x, y);
        out.inside = (from - 1.0) * std::min(part.b.x, part.b.y);
        out.nx = x;
        out.ny = y;
        out.along = part.from;
        break;
    }
    case Form::Limb: {
        const double dx = part.b.x - part.a.x;
        const double dy = part.b.y - part.a.y;
        const double length = (dx * dx) + (dy * dy);
        const double t =
            length > 1e-9 ? std::clamp((((p.x - part.a.x) * dx) + ((p.y - part.a.y) * dy)) / length, 0.0, 1.0)
                          : 0.0;
        const double thick = part.ra + ((part.rb - part.ra) * t);
        const Spot on = between(part.a, part.b, t);
        out.inside = std::hypot(p.x - on.x, p.y - on.y) - thick;
        out.nx = (p.x - on.x) / thick;
        out.ny = (p.y - on.y) / thick;
        out.along = part.from + ((part.to - part.from) * t);
        break;
    }
    case Form::Ear: {
        const std::array<Spot, 3> corners = {part.a, part.b, part.c};
        double nearest = 1e9;
        bool within = true;
        for (std::size_t i = 0; i < 3; ++i)
        {
            const Spot from = corners[i];
            const Spot to = corners[(i + 1) % 3];
            const double dx = to.x - from.x;
            const double dy = to.y - from.y;
            const double t = std::clamp(
                (((p.x - from.x) * dx) + ((p.y - from.y) * dy)) / ((dx * dx) + (dy * dy)), 0.0, 1.0);
            nearest = std::min(nearest, std::hypot(p.x - from.x - (dx * t), p.y - from.y - (dy * t)));
            within = within && ((dx * (p.y - from.y)) - (dy * (p.x - from.x))) <= 0.0;
        }
        out.inside = (within ? -nearest : nearest) - part.ra;
        out.nx = -0.35;
        out.ny = -0.45;
        break;
    }
    }
    return out;
}

struct Box
{
    double left = 0.0;
    double top = 0.0;
    double right = 0.0;
    double bottom = 0.0;
};

Box boxOf(const Part& part)
{
    if (part.form == Form::Oval)
    {
        return {part.a.x - part.b.x, part.a.y - part.b.y, part.a.x + part.b.x, part.a.y + part.b.y};
    }
    const double around = std::max(part.ra, part.rb);
    Box box{std::min(part.a.x, part.b.x), std::min(part.a.y, part.b.y), std::max(part.a.x, part.b.x),
            std::max(part.a.y, part.b.y)};
    if (part.form == Form::Ear)
    {
        box = {std::min(box.left, part.c.x), std::min(box.top, part.c.y), std::max(box.right, part.c.x),
               std::max(box.bottom, part.c.y)};
    }
    return {box.left - around, box.top - around, box.right + around, box.bottom + around};
}

// Which of its colors a place of the cat has.
const Ramp& rampAt(const Fur& fur, const Pose& pose, const Under& under, Spot p)
{
    const Part& part = *under.part;
    const bool sits = part.form == Form::Oval && part.where == Where::Body;
    switch (part.where)
    {
    case Where::Head: {
        const double x = p.x - pose.head.x - pose.faceX;
        const double y = p.y - pose.head.y - pose.faceY;
        const double wide = std::abs(x);
        const bool muzzle = std::hypot(x / 4.3, (y - 3.3) / 2.7) < 1.0;
        switch (fur.pattern)
        {
        case Pattern::Tabby:
            if (muzzle)
            {
                return fur.pale;
            }
            if ((y < -2.9 && (wide < 0.55 || (wide > 1.7 && wide < 2.8 && y < -3.4))) ||
                (wide > 5.6 && (std::abs(y - 0.4) < 0.55 || std::abs(y - 2.5) < 0.55)))
            {
                return fur.mark;
            }
            return fur.main;
        case Pattern::Points:
            return std::hypot(x / 5.4, (y - 1.3) / 5.0) < 1.0 ? fur.mark : fur.main;
        case Pattern::Patches:
            return !muzzle && x < -1.2 && y < 1.4  ? fur.mark
                   : !muzzle && x > 1.6 && y < 0.2 ? fur.other
                                                   : fur.main;
        case Pattern::Tuxedo:
            return muzzle || (y > -4.8 && y < 2.0 && wide < 0.35 + ((y + 4.8) * 0.3)) ? fur.pale : fur.main;
        case Pattern::Plain:
            return muzzle ? fur.pale : fur.main;
        }
        return fur.main;
    }
    case Where::Ear:
        return fur.pattern == Pattern::Points    ? fur.mark
               : fur.pattern == Pattern::Patches ? (part.a.x < pose.head.x ? fur.mark : fur.other)
                                                 : fur.main;
    case Where::Leg:
        switch (fur.pattern)
        {
        case Pattern::Tabby:
            if (under.along > 0.93)
            {
                return fur.pale;
            }
            if (part.form == Form::Oval)
            {
                // The thigh: short stripes from its outer side.
                const double out = part.a.x < 0.0 ? -under.nx : under.nx;
                return out > 0.3 && (std::abs(under.ny + 0.42) < 0.13 || std::abs(under.ny - 0.02) < 0.13)
                           ? fur.mark
                           : fur.main;
            }
            // A leg: from its outer side too.
            return under.nx * (part.a.x < 0.0 ? -1.0 : 1.0) > -0.1 &&
                           ((under.along > 0.26 && under.along < 0.38) ||
                            (under.along > 0.54 && under.along < 0.66))
                       ? fur.mark
                       : fur.main;
        case Pattern::Points:
            return under.along > 0.5 ? fur.mark : fur.main;
        case Pattern::Tuxedo:
            return under.along > 0.6 ? fur.pale : fur.main;
        case Pattern::Patches:
            return under.along <= 0.0 && part.a.x < 0.0 ? fur.mark : fur.main;
        case Pattern::Plain:
            return fur.main;
        }
        return fur.main;
    case Where::Tail:
        switch (fur.pattern)
        {
        case Pattern::Tabby:
            return under.along > 0.88 || std::fmod(under.along * 5.2, 1.0) < 0.4 ? fur.mark : fur.main;
        case Pattern::Points:
            return fur.mark;
        case Pattern::Patches:
            return under.along < 0.45 ? fur.other : under.along < 0.8 ? fur.mark : fur.main;
        case Pattern::Tuxedo:
            return under.along > 0.86 ? fur.pale : fur.main;
        case Pattern::Plain:
            return fur.main;
        }
        return fur.main;
    case Where::Body:
        break;
    }
    // The body: seen from the side it has a back and a belly, sitting it has a front.
    const double tuft = std::abs(p.x - (std::floor((p.x + 1.1) / 2.2) * 2.2)); // the bib ends in points
    const bool front = sits && part.b.x < 14.0 && std::abs(p.x) < 4.6 && p.y > -19.0 &&
                       p.y < -11.0 + (std::abs(p.x) * -0.7) - (tuft * 1.5);
    const bool belly = !sits && under.ny > 0.6;
    switch (fur.pattern)
    {
    case Pattern::Tabby: {
        if (front || belly)
        {
            return fur.pale;
        }
        const double slant = p.x + (p.y * 0.22);
        const double at = slant - (std::floor(slant / 4.3) * 4.3);
        const double low = sits ? 0.7 : 0.3;
        return at < 1.5 && under.ny < low ? fur.mark : fur.main;
    }
    case Pattern::Patches:
        return front || belly                                            ? fur.main
               : std::hypot((p.x + 7.0) / 6.4, (p.y + 17.0) / 6.0) < 1.0 ? fur.other
               : std::hypot((p.x - 5.6) / 5.0, (p.y + 17.4) / 5.4) < 1.0 ? fur.mark
                                                                         : fur.main;
    case Pattern::Tuxedo:
        return front || belly ? fur.pale : fur.main;
    case Pattern::Plain:
        return front || belly ? fur.pale : fur.main;
    case Pattern::Points:
        break;
    }
    return fur.main;
}

// The face, pixel by pixel. `x`, `y`: its middle, in cells; `fine`: cells a logical pixel.
template <class Put>
void drawFace(const Fur& fur, const Pose& pose, int x, int y, double fine, Put put)
{
    const auto cells = [fine](double length) { return static_cast<int>(std::lround(length * fine)); };
    const Color dark = blend(fur.line, {14, 12, 20, 255}, 0.55);
    // Shut, an eye is a line: a light one on dark fur.
    const Color& around = fur.pattern == Pattern::Points ? fur.mark[1] : fur.main[1];
    const Color shut =
        around.r + around.g + around.b < 330 ? blend(around, {255, 255, 255, 255}, 0.62) : dark;
    const int apart = cells(3.7);
    for (const int side : {-1, 1})
    {
        const int middle = x + (side * apart);
        const int row = y + cells(0.2) + static_cast<int>(std::lround(side * apart * pose.tilt));
        if (pose.eyes == Eyes::Closed || pose.eyes == Eyes::Happy)
        {
            // An arc: down asleep, up when it is glad.
            const int reach = std::max(1, cells(1.7));
            for (int at = -reach; at <= reach; ++at)
            {
                const double bent = 1.0 - (static_cast<double>(at * at) / (reach * reach));
                const int drop = static_cast<int>(std::lround(bent * std::max(1.0, fine * 1.2)));
                put(middle + at, row + (pose.eyes == Eyes::Happy ? cells(0.9) - drop : cells(0.4) + drop),
                    shut, 1.0);
            }
            continue;
        }
        // Large and round: dark, with the light of the iris at the bottom.
        const bool wide = pose.eyes == Eyes::Wide;
        const int across = std::max(4, cells(wide ? 4.6 : 4.1));
        const int high = std::max(5, cells(wide ? 5.6 : 5.0));
        const int left = side < 0 ? middle - (across / 2) : middle - ((across - 1) / 2);
        const int top = row - (high / 2);
        for (int v = 0; v < high; ++v)
        {
            for (int u = 0; u < across; ++u)
            {
                const double ex = ((u + 0.5) / across * 2.0) - 1.0;
                const double ey = ((v + 0.5) / high * 2.0) - 1.0;
                if (std::pow(std::abs(ex), wide ? 2.0 : 2.4) + std::pow(std::abs(ey), wide ? 2.0 : 2.4) > 1.0)
                {
                    continue;
                }
                const double px = ex - (pose.lookX * 0.34);
                const double py = ey - (pose.lookY * 0.3) + (wide ? 0.0 : 0.2);
                const bool pupil = std::hypot(px / (wide ? 0.62 : 0.92), py / (wide ? 0.7 : 0.85)) < 1.0;
                put(left + u, top + v,
                    pupil || v == 0 ? dark
                    : ey > 0.5      ? blend(fur.iris, {255, 255, 255, 255}, 0.25)
                                    : fur.iris,
                    1.0);
            }
        }
        // A light in each, on the same side; a smaller one across from it when there is room.
        const int spark = std::max(1, cells(1.1));
        for (int v = 0; v < spark; ++v)
        {
            for (int u = 0; u < spark; ++u)
            {
                put(left + 1 + u, top + 1 + v, {255, 255, 255, 255}, 1.0);
            }
        }
        if (across >= 6)
        {
            put(left + across - 2, top + high - 3, {255, 255, 255, 255}, 0.75);
        }
    }
    // The nose, and the mouth under it.
    const int nose = y + cells(2.7);
    const int half = std::max(1, cells(0.9));
    for (int at = -half; at <= half; ++at)
    {
        put(x + at, nose, fur.pink, 1.0);
    }
    for (int at = -half + 1; at <= half - 1; ++at)
    {
        put(x + at, nose + 1, blend(fur.pink, fur.line, 0.22), 1.0);
    }
    const Color lips = blend(fur.pale[2], fur.line, 0.62);
    const int under = nose + 2;
    if (pose.mouthOpen)
    {
        const int gape = std::max(1, cells(1.0));
        for (int v = 0; v <= gape; ++v)
        {
            for (int at = -gape; at <= gape; ++at)
            {
                put(x + at, under + v, v == 0 || std::abs(at) == gape ? dark : blend(fur.pink, dark, 0.25),
                    1.0);
            }
        }
    }
    else
    {
        put(x, under, lips, 1.0);
        const int smile = std::max(1, cells(1.0));
        for (int at = 1; at <= smile; ++at)
        {
            put(x - at, under + 1, lips, 1.0);
            put(x + at, under + 1, lips, 1.0);
        }
        put(x - smile - 1, under, lips, 1.0);
        put(x + smile + 1, under, lips, 1.0);
        if (pose.tongue)
        {
            for (int at = 0; at <= smile; ++at)
            {
                put(x + at, under + 2, {255, 120, 140, 255}, 1.0);
                put(x + at, under + 1, {255, 146, 160, 255}, 1.0);
            }
        }
    }
    if (pose.blush)
    {
        for (const int side : {-1, 1})
        {
            for (int at = 0; at < std::max(2, cells(2.0)); ++at)
            {
                put(x + (side * (cells(5.0) + at)), y + cells(3.0), {255, 110, 130, 255}, 0.55);
            }
        }
    }
    // Whiskers, past the edge of its face.
    const Color hair = blend(fur.pale[0], {255, 255, 255, 255}, 0.5);
    for (const int side : {-1, 1})
    {
        const int from = cells(5.6);
        const int to = cells(10.6);
        for (int at = from; at <= to; ++at)
        {
            const double part = static_cast<double>(at - from) / (to - from);
            put(x + (side * at), y + cells(2.6) - static_cast<int>(std::lround(part * 1.3 * fine)), hair,
                0.85 - (part * 0.35));
            put(x + (side * at), y + cells(4.2) + static_cast<int>(std::lround(part * 0.6 * fine)), hair,
                0.85 - (part * 0.35));
        }
    }
}

// What rises over its head: hearts, or z's, in pixels of its own size.
constexpr std::array<std::string_view, 7> kHeart = {".DD.DD.", "DXXDXXD", "DLXXXXD", "DXXXXXD",
                                                    ".DXXXD.", "..DXD..", "...D..."};
constexpr std::array<std::string_view, 5> kDream = {"XXXXX", "...X.", "..X..", ".X...", "XXXXX"};

template <std::size_t N, class Put>
void stamp(const std::array<std::string_view, N>& shape, int x, int y, double cover, bool heart, Put put)
{
    for (std::size_t row = 0; row < N; ++row)
    {
        for (std::size_t column = 0; column < shape[row].size(); ++column)
        {
            const char letter = shape[row][column];
            if (letter != '.')
            {
                put(x + static_cast<int>(column), y + static_cast<int>(row),
                    !heart          ? Color{255, 255, 255, 255}
                    : letter == 'D' ? Color{176, 32, 72, 255}
                    : letter == 'L' ? Color{255, 214, 224, 255}
                                    : Color{255, 92, 128, 255},
                    cover);
            }
        }
    }
}

template <class Put>
void drawAura(const PetLook& look, int x, int y, double fine, Put put)
{
    const bool loved = look.doing == PetDoing::Loved;
    if (!loved && look.doing != PetDoing::Sleep)
    {
        return;
    }
    const double lasts = loved ? 1.3 : 3.6;
    const int count = loved ? 3 : 2;
    for (int i = 0; i < count; ++i)
    {
        const double at = (look.since / lasts) - (static_cast<double>(i) / count);
        if (at < 0.0 || (loved && look.since > 2.0 && at >= 1.0))
        {
            continue;
        }
        const double part = at - std::floor(at);
        const double cover = std::min({1.0, part * 5.0, (1.0 - part) * 2.5});
        const double sway = std::sin((part + i) * 2.0 * kPi) * 1.8;
        const int up = static_cast<int>(std::lround(part * 15.0 * fine));
        if (loved)
        {
            const double beside = std::array{-7.0, 3.0, -2.0}[static_cast<std::size_t>(i)];
            stamp(kHeart, x + static_cast<int>(std::lround((beside + sway) * fine)), y - up - 4, cover, true,
                  put);
        }
        else
        {
            stamp(kDream, x + static_cast<int>(std::lround((4.0 + (i * 2.0) + sway) * fine)), y - up,
                  cover * 0.9, false, put);
        }
    }
}

} // namespace

double fineCatRests(const PetLook& look) noexcept
{
    if (look.doing == PetDoing::Sleep)
    {
        return look.since < kLiesDown ? 0.05 : 0.17;
    }
    const double washing = std::fmod(look.since, kWashEvery);
    const double restless = std::fmod(look.since, kFlickEvery);
    return (washing > kWashFrom - 0.2 && washing < kWashTo) || restless > kFlickFrom - 0.2 ? 0.075 : 0.16;
}

providers::IconPixels drawFineCat(std::string_view coat, const PetLook& look, double scale)
{
    const Fur& fur = furOf(coat);
    const Pose pose = poseOf(look);
    // Its pixels are the screen's, two by two from 200% on: small, and still pixels.
    const int cell = std::max(1, static_cast<int>(std::floor(scale + 0.01)));
    const double fine = scale / cell; // cells a logical pixel
    const int wide = static_cast<int>(std::lround(kFineCatWidth * fine));
    const int high = static_cast<int>(std::lround((kFineCatHeight + kFineCatAbove) * fine));
    const double middle = wide / 2.0;
    const auto spotOf = [&](double column, double row) {
        const double x = (column + 0.5 - middle) / fine;
        return Spot{look.left ? -x : x, (row + 0.5 - high) / fine};
    };

    // What is under each cell.
    std::vector<Under> cells(static_cast<std::size_t>(wide) * static_cast<std::size_t>(high));
    const auto at = [&](int column, int row) -> Under* {
        return column < 0 || row < 0 || column >= wide || row >= high
                   ? nullptr
                   : &cells[(static_cast<std::size_t>(row) * static_cast<std::size_t>(wide)) +
                            static_cast<std::size_t>(column)];
    };
    for (std::size_t i = 0; i < pose.layers.size(); ++i)
    {
        for (const Part& part : pose.layers[i].parts)
        {
            // Only where it can be.
            const Box box = boxOf(part);
            const double left = look.left ? -box.right : box.left;
            const double right = look.left ? -box.left : box.right;
            const int firstColumn = std::max(0, static_cast<int>(std::floor(middle + (left * fine))) - 1);
            const int lastColumn =
                std::min(wide - 1, static_cast<int>(std::ceil(middle + (right * fine))) + 1);
            const int firstRow = std::max(0, static_cast<int>(std::floor(high + (box.top * fine))) - 1);
            const int lastRow =
                std::min(high - 1, static_cast<int>(std::ceil(high + (box.bottom * fine))) + 1);
            for (int row = firstRow; row <= lastRow; ++row)
            {
                for (int column = firstColumn; column <= lastColumn; ++column)
                {
                    Under& known = *at(column, row);
                    if (known.part != nullptr && known.layer < static_cast<int>(i))
                    {
                        continue; // something nearer is there
                    }
                    Under here = measured(part, spotOf(column, row));
                    if (here.inside < known.inside)
                    {
                        here.layer = static_cast<int>(i);
                        known = here;
                    }
                }
            }
        }
    }

    PetCanvas out(wide * cell, high * cell);
    const auto put = [&](int column, int row, const Color& color, double cover) {
        out.block(column * cell, row * cell, cell, color, cover);
    };
    constexpr std::array<std::pair<int, int>, 4> kBeside = {{{0, -1}, {0, 1}, {-1, 0}, {1, 0}}};
    // The light comes from the upper left of the screen, wherever it faces.
    constexpr double kLightX = -0.46;
    constexpr double kLightY = -0.74;
    constexpr double kLightZ = 0.49;
    for (int row = 0; row < high; ++row)
    {
        for (int column = 0; column < wide; ++column)
        {
            const Under& here = *at(column, row);
            if (here.part == nullptr)
            {
                bool edge = false;
                bool over = false; // the edge on top is thinner to the eye: the light eats it
                for (const auto& [dx, dy] : kBeside)
                {
                    const Under* const other = at(column + dx, row + dy);
                    if (other != nullptr && other->part != nullptr)
                    {
                        edge = true;
                        over = over || dy == 1;
                    }
                }
                if (edge)
                {
                    put(column, row, over ? blend(fur.line, fur.main[3], 0.45) : fur.line, 1.0);
                }
                continue;
            }
            const Spot p = spotOf(column, row);
            const Layer& layer = pose.layers[static_cast<std::size_t>(here.layer)];
            // Something nearer lies on it here.
            Edge edge = Edge::None;
            for (const auto& [dx, dy] : kBeside)
            {
                const Under* const other = at(column + dx, row + dy);
                if (other != nullptr && other->part != nullptr && other->layer < here.layer)
                {
                    edge = std::max(edge, pose.layers[static_cast<std::size_t>(other->layer)].edge);
                }
            }
            if (edge == Edge::Line)
            {
                put(column, row, blend(fur.line, rampAt(fur, pose, here, p)[3], 0.35), 1.0);
                continue;
            }
            if (here.part->where == Where::Ear && here.inside < -1.35)
            {
                put(column, row, here.inside < -2.0 ? fur.pink : blend(fur.pink, fur.line, 0.25), 1.0);
                continue;
            }
            const double nx = look.left ? -here.nx : here.nx;
            const double flat = std::min(1.0, (here.nx * here.nx) + (here.ny * here.ny));
            const double light = (nx * kLightX) + (here.ny * kLightY) + (std::sqrt(1.0 - flat) * kLightZ);
            int tone = light > 0.8 ? 0 : light > 0.12 ? 1 : light > -0.34 ? 2 : 3;
            // The head's shadow on what is under it.
            if (here.part->where != Where::Head && here.part->where != Where::Ear)
            {
                const double x = (p.x - pose.head.x - (look.left ? -0.8 : 0.8)) / kHeadX;
                const double y = (p.y - pose.head.y - 2.4) / kHeadY;
                if ((x * x) + (y * y) < 1.0)
                {
                    ++tone;
                }
            }
            tone += layer.shade + (edge == Edge::Soft ? 1 : 0);
            put(column, row, rampAt(fur, pose, here, p)[static_cast<std::size_t>(std::clamp(tone, 0, 3))],
                1.0);
        }
    }

    const auto columnOf = [&](double x) {
        return static_cast<int>(std::floor(middle + ((look.left ? -x : x) * fine)));
    };
    const auto rowOf = [&](double y) { return static_cast<int>(std::floor(high + (y * fine))); };
    Pose face = pose; // (its eyes look where the mouse is on the screen: that side is not turned)
    if (look.left)
    {
        face.tilt = -pose.tilt;
    }
    drawFace(fur, face, columnOf(pose.head.x + pose.faceX), rowOf(pose.head.y + pose.faceY), fine, put);
    drawAura(look, columnOf(pose.head.x), rowOf(pose.head.y - 11.0), fine, put);
    return std::move(out.pixels);
}

} // namespace rmw::barapp
