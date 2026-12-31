#pragma once

#include "MenuWindow.hpp"

#include "rmw/bar/Geometry.hpp"
#include "rmw/domain/Rice.hpp"

#include <slint-interpreter.h>

#include <cstdint>

namespace rmw::barapp
{

// What a menu, a panel or a tip takes from the bar it opens from.
struct PanelLook
{
    slint::Color tint;
    slint::Color foreground;
    slint::Color accent;
    double radius = 14.0; // logical pixels
    domain::BarPosition edge = domain::BarPosition::Bottom;
};

[[nodiscard]] PanelLook lookOf(const slint::interpreter::ComponentInstance& bar);
// Sets the ones of "tint", "foreground", "accent" and "radius" the panel has.
void wear(const slint::interpreter::ComponentInstance& panel, const PanelLook& look, double radius);

// Where a panel goes: on the bar's inner side, centered on `at` (the click) along the bar, inside the
// monitor's work area. Physical pixels.
[[nodiscard]] bar::Rect panelRect(domain::BarPosition edge, const bar::Rect& barRect, const bar::Rect& work,
                                  std::int32_t atX, std::int32_t atY, std::int32_t width, std::int32_t height,
                                  std::int32_t gap) noexcept;

// What a panel is placed by: the bar where it was when the panel opened, and its monitor.
struct PanelAnchor
{
    bar::Rect bar;
    bar::Rect work;
    double scale = 1.0;
    std::int32_t x = 0; // the mouse
    std::int32_t y = 0;
};
// At the mouse, for what is on no bar: a point that opens to the side of the screen with more room (`edge`: where
// it opens from).
[[nodiscard]] PanelAnchor anchorAtMouse(domain::BarPosition& edge);
// From a bar's window (HWND), where the mouse is now. Its rectangle is empty when there is no such window.
[[nodiscard]] PanelAnchor anchorOf(void* barWindow);

} // namespace rmw::barapp
