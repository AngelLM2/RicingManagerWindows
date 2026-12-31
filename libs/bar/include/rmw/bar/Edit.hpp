#pragma once

#include "rmw/domain/Rice.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

// Changes made to a bar on the screen, as its rice's file takes them.
namespace rmw::bar
{

// `raw` is the bar as its file writes it (its skin and style unread, its colors by their names); `before` and
// `now` are it as it shows, whole and with real colors. What `keys` name ("thickness", "left"...) becomes as
// in `now`; the rest of the file's bar stays as it is written. A color the palette has is written by its
// name: another palette changes it too.
void writeChange(domain::BarConfig& raw, const domain::BarConfig& before, const domain::BarConfig& now,
                 std::span<const std::string> keys, std::span<const domain::PaletteEntry> palette);

// The bar as one of the ready ones: its place, size, shape and widgets, with the colors `bar` has and what
// its widgets were told (the dock's apps, the clock's form).
[[nodiscard]] domain::BarConfig inStyle(const domain::BarConfig& bar, domain::BarStyle style);
// The same in the file: `raw` starts from the style, and writes only what is its own.
void writeStyle(domain::BarConfig& raw, const domain::BarConfig& shown, domain::BarStyle style,
                std::span<const domain::PaletteEntry> palette);

// `color` by its name in the palette, when it is one of it.
[[nodiscard]] std::optional<domain::ColorRef> named(const std::optional<domain::ColorRef>& color,
                                                    std::span<const domain::PaletteEntry> palette);

} // namespace rmw::bar
