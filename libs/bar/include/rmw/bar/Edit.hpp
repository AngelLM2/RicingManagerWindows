#pragma once

#include "rmw/domain/Rice.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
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

// A bar while its icons are moved around: an app of a dock is a tile of its own, and so is "the other open
// apps", so each can go anywhere on the bar. `dock`: which of the bar's docks a tile comes from.
struct Tile
{
    domain::BarItem item; // the widget; an app's: its dock, for what it was told
    std::size_t dock = 0;
    std::string app;   // the id of a pinned app; "" otherwise
    bool rest = false; // the other apps with a window open
};
using Tiles = std::array<std::vector<Tile>, 3>;

// The bar's widgets, a dock in tiles.
[[nodiscard]] Tiles tilesOf(const domain::BarConfig& bar);
// And back: tiles of apps side by side are one dock. The one with "the other open apps" shows them; an app
// put somewhere else has a dock for itself, which shows nothing more (`others` = false).
void gather(domain::BarConfig& bar, const Tiles& tiles);
// Whether a dock shows the open apps that are not pinned to it.
[[nodiscard]] bool showsOthers(const domain::BarItem& dock);

// The apps pinned to a dock, and how many of them come before the other open ones. In the file, a "*" among
// them
// (`pinned = ["a", "*", "b"]`) stands for those; without one they come last.
inline constexpr std::string_view kOpenApps = "*";
struct DockPins
{
    std::vector<std::string> ids; // once each
    std::size_t before = 0;
    friend bool operator==(const DockPins&, const DockPins&) = default;
};
[[nodiscard]] DockPins pinsOf(const domain::BarItem& dock);
void setPins(domain::BarItem& dock, const DockPins& pins);
// The bar but for which apps its docks have, and in which order: what the bar on the screen follows as it is,
// without being made again.
[[nodiscard]] domain::BarConfig withoutPins(domain::BarConfig bar);

// A bar pulled by an end, or carried along its edge. All in pixels along the edge: [from, to) is the bar as
// it was taken, `low` and `high` where it can be (`edge`: the whole of it), `by` how far the pointer went. A
// bar in the middle grows to both sides; it holds on to the middle, to the ends and to the length of what it
// shows
// (`content`) when near them.
struct Span
{
    double from = 0.0;
    double to = 0.0;
};
struct Stretch
{
    domain::BarLength length;
    double place = 50.0;
};
enum class Grip : std::uint8_t
{
    Start,
    End,
    Whole,
};
[[nodiscard]] Stretch stretched(Grip grip, const Span& was, double low, double high, double edge, double by,
                                double content, double least, double scale);

// `color` by its name in the palette, when it is one of it.
[[nodiscard]] std::optional<domain::ColorRef> named(const std::optional<domain::ColorRef>& color,
                                                    std::span<const domain::PaletteEntry> palette);

} // namespace rmw::bar
