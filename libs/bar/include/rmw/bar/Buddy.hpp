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
};
inline constexpr std::size_t kKinds = 4;

[[nodiscard]] std::string_view idOf(Kind kind) noexcept; // "cat"...
[[nodiscard]] std::optional<Kind> kindOf(std::string_view id) noexcept;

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
    float flop = 0.0F;         // on its back
    std::array<Leg, 4> legs{}; // front left, front right, hind left, hind right
    float reachLeft = 0.0F;    // a front paw put out, 0..1
    float reachRight = 0.0F;
    float reachUp = 0.5F; // how high the paws go
    float points = 0.0F;  // its right paw is at a place of the screen: the very tip of the pointer
    float handX = 0.0F;   // that place, from its feet, up is positive
    float handY = 0.0F;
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

} // namespace rmw::bar::buddy
