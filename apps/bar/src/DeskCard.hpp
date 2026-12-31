#pragma once

#include "Material.hpp"
#include "Widgets.hpp"

#include "rmw/domain/Color.hpp"
#include "rmw/domain/Rice.hpp"

#include <slint-interpreter.h>

#include <memory>
#include <optional>

// A widget's card (apps/bar/ui/desk.slint): made and colored the same on the desktop (Desk.cpp) and in the
// lock screen's picture (LockWidgets.cpp).
namespace rmw::barapp
{

inline constexpr double kCardRadius = 26.0; // logical pixels
inline constexpr double kCardShadow = 18.0; // logical pixels around it
inline constexpr double kCardShadowDepth = 0.34;

// The component every card is made of, compiled once for all who hold it; null when Slint refuses it.
// UI thread.
[[nodiscard]] std::shared_ptr<const slint::interpreter::ComponentDefinition> deskDefinition();

// What it is made of, and the colors it is written in, over `behind`: what is there on the whole.
struct CardColors
{
    std::optional<Finish> finish; // its ground; none: it has none
    domain::Color tint;           // its material's
    domain::Color ground;         // what the words are read against
    domain::Color ink;
    domain::Color accent;
    domain::Color on; // over the accent
};
// `accent`: the look's, for a widget with none of its own; `scale`: pixels Slint draws for a logical one.
[[nodiscard]] CardColors cardColors(const domain::DeskWidget& widget, const domain::Color& behind,
                                    const std::optional<domain::Color>& accent, double scale);

// Tells a new card what it is; its colors.
void setKind(const Instance& card, const domain::DeskWidget& widget);
void setColors(const Instance& card, const CardColors& colors);

} // namespace rmw::barapp
