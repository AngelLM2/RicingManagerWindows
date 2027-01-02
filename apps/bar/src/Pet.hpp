#pragma once

#include "rmw/domain/Rice.hpp"
#include "rmw/providers/Windows.hpp"

#include <cstdint>
#include <random>
#include <string>
#include <string_view>

// The pet that walks on the bar: how it looks (drawn here, pixel by pixel: no files) and what it does with
// its time. No Windows: the tests and tools/preview draw it anywhere.
namespace rmw::barapp
{

enum class PetDoing : std::uint8_t
{
    Walk,
    Sit,
    Sleep,
    Fall,
    Held,  // in the person's hand
    Loved, // just petted
};

// One moment of it.
struct PetLook
{
    PetDoing doing = PetDoing::Sit;
    double since = 0.0; // seconds it has been at it
    bool left = false;  // which way it faces
    double lookX = 0.0; // where its eyes are turned (the "eyes" creature's), -1..1
    double lookY = 0.0;
    int stage = 2; // of an animal of the mouse: how far along it is (bar::buddy::stageOf)
};

// A picture of it. It stands on the lower edge, in the middle; above it there is room for what it dreams of.
[[nodiscard]] providers::IconPixels drawPet(const domain::PetConfig& pet, const PetLook& look, double scale);
// How much larger than the smallest one it is.
[[nodiscard]] double petTimes(domain::DeskSize size) noexcept;
// How long one of its pictures lasts while it stays where it is, seconds.
[[nodiscard]] double petRests(const domain::PetConfig& pet, const PetLook& look) noexcept;
// The room the smallest of any of them takes on its feet, logical pixels.
inline constexpr double kPetWide = 34.0;
inline constexpr double kPetTall = 38.0;
// Sitting, in the middle of a square: for the panel that offers it.
[[nodiscard]] providers::IconPixels petPortrait(std::string_view kind, std::string_view coat, int side);
[[nodiscard]] std::string petName(std::string_view coat, bool pt);

// Where it is and what it is up to, in physical pixels of the screen: it walks along a ledge (the bar's edge,
// the bottom of the screen), sits, naps, and falls when nothing holds it.
class PetMind
{
public:
    struct Ledge
    {
        double left = 0.0;
        double right = 0.0;
        double floor = 0.0; // y

        friend bool operator==(const Ledge&, const Ledge&) = default;
    };

    explicit PetMind(std::uint32_t seed);

    void setLedge(const Ledge& ledge, double scale);
    void step(double seconds);

    void grab();
    void carry(double x, double y); // its middle, and its feet
    void letGo(double speedX, double speedY);
    void love();
    void nap();

    [[nodiscard]] double x() const noexcept { return m_x; }
    [[nodiscard]] double y() const noexcept { return m_y; }
    [[nodiscard]] PetLook look() const noexcept { return m_look; }
    // It moves: every frame counts. Otherwise a few a second will do.
    [[nodiscard]] bool moving() const noexcept
    {
        return m_look.doing == PetDoing::Fall || m_look.doing == PetDoing::Held || m_y > m_ledge.floor;
    }

private:
    void become(PetDoing doing);
    void next(); // what it does after this
    [[nodiscard]] double between(double least, double most);

    std::mt19937 m_random;
    Ledge m_ledge;
    double m_scale = 1.0;
    bool m_placed = false;
    double m_x = 0.0;
    double m_y = 0.0;
    double m_speedX = 0.0; // pixels a second, falling
    double m_speedY = 0.0;
    double m_target = 0.0; // where it walks to
    double m_lasts = 0.0;  // how long it stays at it
    PetLook m_look;
};

} // namespace rmw::barapp
