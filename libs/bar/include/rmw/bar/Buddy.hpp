#pragma once

#include "rmw/domain/Color.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

// The animal of the mouse: a cat, a dog, a rabbit or a hamster that is the pointer itself (or stays beside
// it) and answers to what the hand does. Drawn by us from a skeleton of round shapes in three dimensions,
// with nothing but arithmetic: no picture of anyone's, any size, any angle.
namespace rmw::bar::buddy
{

enum class Kind : std::uint8_t
{
    Cat,
    Dog,
    Rabbit,
    Hamster,
    // The four of the elements, ours from the name to the last hair: animals of Brazil.
    Brasa,  // fire: a pup of a maned wolf
    Mare,   // water: a capybara
    Broto,  // leaves: an armadillo that rolls up
    Faisca, // lightning: a lion tamarin
};
inline constexpr std::size_t kKinds = 8;

// The sections they are shown in.
enum class Family : std::uint8_t
{
    Friends,
    Elements,
};
[[nodiscard]] constexpr Family familyOf(Kind kind) noexcept
{
    return kind >= Kind::Brasa ? Family::Elements : Family::Friends;
}

[[nodiscard]] std::string_view idOf(Kind kind) noexcept; // "cat"...
[[nodiscard]] std::optional<Kind> kindOf(std::string_view id) noexcept;

// How far along one is, by all the time the person has focused: a cub, a young one (with a collar), a grown one, and
// one of legend, with sparks around it.
inline constexpr std::array<std::int64_t, 4> kStages = {0, 5 * 3'600, 25 * 3'600, 100 * 3'600}; // seconds
[[nodiscard]] constexpr int stageOf(std::int64_t focused) noexcept
{
    int stage = 0;
    for (int i = 1; i < static_cast<int>(kStages.size()); ++i)
    {
        stage = focused >= kStages[static_cast<std::size_t>(i)] ? i : stage;
    }
    return stage;
}

// A coat of one of them.
struct Coat
{
    std::string_view id;
    std::string_view name; // in English; the settings window has the other words
    std::string_view nome; // in Portuguese
};
[[nodiscard]] std::span<const Coat> coatsOf(Kind kind) noexcept;

// What it holds, chases or rides.
enum class Toy : std::uint8_t
{
    None,
    Favorite, // a ball of yarn, a ball, a carrot, a sunflower seed
    Wheel,    // the hamster's
};

struct Leg
{
    float swing = 0.0F; // forward 1, back -1
    float lift = 0.0F;  // off the ground, 0..1
};

// How it stands at one instant. Angles in radians.
struct Pose
{
    float yaw = 0.0F;    // 0: it faces us; a quarter turn: to the right
    float roll = 0.0F;   // the whole of it, in the plane of the screen
    float lift = 0.0F;   // off the ground
    float squash = 1.0F; // 1.1: taller and thinner; 0.9: the other way
    float sit = 1.0F;    // 0: on four legs
    float lie = 0.0F;
    float ball = 0.0F;         // rolled up
    float spin = 0.0F;         // how far the ball has rolled
    float bow = 0.0F;          // a stretch: chest down, hips up
    float pitch = 0.0F;        // its chest over its hips, units: a body that gallops rocks
    float gather = 0.0F;       // 1: its back is round and its feet are together; -1: stretched out
    float flop = 0.0F;         // on its back
    std::array<Leg, 4> legs{}; // front left, front right, hind left, hind right
    float reachLeft = 0.0F;    // a front paw put out, 0..1
    float reachRight = 0.0F;
    float reachUp = 0.5F; // how high the paws go
    float leaps = 0.0F;  // in the air: its front paws out, its hind ones behind
    float hit = 0.0F;    // it has just landed on what was clicked
    float arrow = 0.0F;  // the small arrow that says where a click falls is seen
    float arrowX = 0.0F; // its tip, from the feet, up is positive
    float arrowY = 0.0F;
    float headYaw = 0.0F; // over the body's
    float headPitch = 0.0F;
    float headRoll = 0.0F;
    float earsBack = 0.0F; // 1: flat
    float earsLag = 0.0F;  // long ears are late: how much they trail behind
    float earsUp = 0.0F;   // and bounce
    float tailLift = 0.5F;
    float tailSway = 0.0F;
    float tailCurl = 0.4F;
    float eyes = 1.0F;  // open
    float smile = 0.0F; // closed happily
    float dizzy = 0.0F;
    float lookX = 0.0F; // where the eyes go, -1..1
    float lookY = 0.0F;
    float pupils = 0.5F; // large in the dark, and before a jump
    float mouth = 0.0F;  // open
    float tongue = 0.0F;
    float blush = 0.35F;
    float breath = 0.0F; // -1..1
    float glow = 0.0F;   // the time of what burns, flows and crackles on it, seconds
    Toy toy = Toy::None;
    float toyX = 0.0F; // from its feet, up is positive
    float toyY = 0.0F;
    float toySpin = 0.0F;
    float toySeen = 1.0F;
};

// A small thing in the air around it.
struct Mark
{
    enum class Shape : std::uint8_t
    {
        Heart,
        Star,
        Sleep, // a z
        Note,
        Drop,
        Spark,
        Ring, // where a click fell
        Dust,
        Dash, // what a landing throws around
        Ember,
        Leaf,
        Bolt,
    };
    Shape shape = Shape::Heart;
    float x = 0.0F; // from its feet, up is positive
    float y = 0.0F;
    float size = 6.0F;
    float turn = 0.0F;
    float seen = 1.0F;
};

struct Look
{
    Kind kind = Kind::Cat;
    std::string_view coat;                      // "": the first
    domain::Color scarf{0xE8, 0x5D, 0x75, 255}; // the look's accent
    bool wearsScarf = true;
};

// The room it needs, in units (a unit is a logical pixel at its middle size), its feet at (kFeetX, kFeetY).
inline constexpr float kWide = 136.0F;
inline constexpr float kTall = 124.0F;
inline constexpr float kFeetX = 68.0F;
inline constexpr float kFeetY = 104.0F;

struct Picture
{
    int width = 0;
    int height = 0;
    std::vector<std::uint32_t> bgra; // premultiplied, row by row, top first
};

// Draws it `scale` pixels to the unit. `into` keeps its memory from one frame to the next.
void draw(const Look& look, const Pose& pose, std::span<const Mark> marks, float scale, Picture& into);
// Only what is around it, the marks and the small arrow, over a picture that is there already, of this same
// scale: for a companion somebody else drew (rmw/model/Model.hpp).
void drawAround(const Look& look, const Pose& pose, std::span<const Mark> marks, float scale, Picture& over);

} // namespace rmw::bar::buddy
