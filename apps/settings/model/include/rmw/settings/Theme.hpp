#pragma once

#include "rmw/domain/Color.hpp"
#include "rmw/domain/Rice.hpp"

#include <cstdint>
#include <string>
#include <vector>

// What the window wears (ADR-0027): the colors of a rice, made readable, and its bar in a few figures for
// the previews. No UI and no Windows here.
namespace rmw::settings
{

// The contrast every rice's window keeps, whatever its palette (WCAG 2: 4.5 for text).
inline constexpr double kInkContrast = 7.0;
inline constexpr double kTextContrast = 4.5;

struct Theme
{
    bool dark = true;
    domain::Color background{0x1A, 0x1B, 0x26};
    domain::Color panel{0x24, 0x28, 0x3B}; // a surface over it
    domain::Color line{0x3A, 0x40, 0x60};  // a quiet border
    domain::Color ink{0xDD, 0xE3, 0xFB};   // text
    domain::Color dim{0xA3, 0xAD, 0xD3};   // second text
    domain::Color accent{0x7A, 0xA2, 0xF7};
    domain::Color onAccent{0x10, 0x13, 0x1F}; // text over the accent
    domain::Color accent2{0xBB, 0x9A, 0xF7};
    domain::Color accent3{0xF7, 0x76, 0x8E};
    domain::Color alert{0xF7, 0x76, 0x8E}; // something is wrong: always a red

    friend bool operator==(const Theme&, const Theme&) = default;
};

// 1 (the same) to 21 (black on white).
[[nodiscard]] double contrast(const domain::Color& a, const domain::Color& b) noexcept;
// `color`, `part` of the way to `other` (0..1).
[[nodiscard]] domain::Color mixed(const domain::Color& color, const domain::Color& other, double part) noexcept;

// The colors for a window that shows `rice`. `darkNow`: whether Windows is dark now, for a rice that leaves
// that to Windows or to a schedule. Any palette works, an empty one too: its colors are used where they
// read, moved toward the text color where they do not.
[[nodiscard]] Theme themeOf(const domain::Rice& rice, bool darkNow);

// A bar as the previews draw it: with its style applied, its colors resolved.
struct BarSummary
{
    domain::BarPosition position = domain::BarPosition::Bottom;
    std::uint32_t thickness = 40;
    double length = 1.0; // 0..1 of the edge
    bool fit = false;    // as long as what it shows
    std::uint32_t radius = 0;
    std::uint32_t gap = 0; // from its own edge
    double opacity = 1.0;
    domain::Color tint;
    domain::Color ink;
    std::vector<std::string> left;
    std::vector<std::string> center;
    std::vector<std::string> right;
    bool lines = false; // its apps are drawn as lines, in its own color
};

[[nodiscard]] BarSummary summaryOf(const domain::BarConfig& bar, const domain::Rice& rice, const Theme& theme);

} // namespace rmw::settings
