#pragma once

#include "rmw/domain/Settings.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

// Tiling (M13): where windows go, without Windows. Every layout is a pure function of the area, how
// many windows there are and the options, so it is tested to the pixel.
namespace rmw::tiling
{

struct Rect
{
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;

    [[nodiscard]] std::int32_t width() const noexcept { return right - left; }
    [[nodiscard]] std::int32_t height() const noexcept { return bottom - top; }
    [[nodiscard]] bool empty() const noexcept { return width() <= 0 || height() <= 0; }
    [[nodiscard]] bool contains(std::int32_t x, std::int32_t y) const noexcept
    {
        return x >= left && x < right && y >= top && y < bottom;
    }
    friend bool operator==(const Rect&, const Rect&) = default;
};

using LayoutKind = domain::TilingLayout;

// The next one, for "change the layout", all of them in turn. Floating is chosen in the settings, never by
// the shortcut (the windows would stop being placed).
[[nodiscard]] LayoutKind nextLayout(LayoutKind layout) noexcept;

// The smallest a window lets itself be made (pixels, its visible frame): Discord, Spotify and many
// others refuse to go under a size of their own. 0: no limit known.
struct Size
{
    std::int32_t width = 0;
    std::int32_t height = 0;
    friend bool operator==(const Size&, const Size&) = default;
};

// Windows (HWNDs, as numbers) and the smallest size each was seen to keep.
using MinimumSizes = std::unordered_map<std::uint64_t, Size>;

struct LayoutOptions
{
    std::int32_t outerGap = 8;              // between the windows and the area's edges (pixels)
    std::int32_t innerGap = 8;              // between two windows
    double masterRatio = 0.55;              // MasterStack, Center, Top, Accordion: the main one's share
    const MinimumSizes* minimums = nullptr; // Workspace::placements gives them to arrange()
    const domain::SplitNode* own = nullptr; // Own: the places the person drew; none: the ones it comes with
    std::size_t focused = 0;                // Accordion: the one that is wide open (Workspace fills it in)
};

// Where each of `count` windows goes in `area`, in their order (the first is the oldest, the master
// of MasterStack). Floating: none (empty). Never smaller than 1x1, never outside the area.
// `minimums` (in the same order; missing ones: no limit): when the room allows, every split gives each
// window at least its minimum, the others sharing what is left; when it does not, the room is shared in
// proportion to the minimums.
[[nodiscard]] std::vector<Rect> arrange(LayoutKind layout, const Rect& area, std::size_t count,
                                        const LayoutOptions& options, std::span<const Size> minimums = {});

// The same, as a tree of cuts: what the person changes by pulling an edge or dropping a window beside
// another. (Monocle and Floating have none: windows side by side.)
[[nodiscard]] domain::SplitNode splitsOf(LayoutKind layout, const Rect& area, std::size_t count,
                                         const LayoutOptions& options, std::span<const Size> minimums = {});
[[nodiscard]] std::vector<Rect> arrange(const domain::SplitNode& splits, const Rect& area, std::size_t count,
                                        const LayoutOptions& options, std::span<const Size> minimums = {});

enum class Direction : std::uint8_t
{
    Left,
    Right,
    Up,
    Down,
};

// The `edge` of the window at `place` goes `by` pixels outward (inward: less than 0), and what is on the
// other side of it gives them. False when nothing changes: that edge is the screen's, or there is no more to
// give.
bool pull(domain::SplitNode& splits, const Rect& area, const LayoutOptions& options,
          std::span<const Size> minimums, std::size_t place, Direction edge, std::int32_t by);
// The window at `moved` leaves its place and goes beside the one at `target`, which gives it half its room.
bool dock(domain::SplitNode& splits, std::size_t moved, std::size_t target, Direction side);
// A window went: the ones beside it take its room, and the later ones count one less.
void dropPlace(domain::SplitNode& splits, std::size_t place);
// One more window, last, without undoing what the person changed. False when `layout` has to start again.
bool addPlace(domain::SplitNode& splits, LayoutKind layout, const Rect& area);
// A place cut in two, side by side or one above the other: the new one comes after it.
bool cutPlace(domain::SplitNode& splits, std::size_t place, bool sideBySide);
// The lines between the parts, for a person who draws the places: pulling the `Right` (side by side) or
// `Down` edge of `place` moves the line.
struct Cut
{
    Rect line; // no thickness across
    bool sideBySide = true;
    std::size_t place = 0;
};
[[nodiscard]] std::vector<Cut> cutsOf(const domain::SplitNode& splits, const Rect& area);
// Where a window let go of at x, y over `slot` lands: beside it (`side`), or in its place, trading (no side).
[[nodiscard]] Rect landing(const Rect& slot, std::int32_t x, std::int32_t y,
                           std::optional<Direction>& side) noexcept;

// Where a window that keeps `minimum` goes when its slot is `slot`: the slot, grown to the minimum and
// moved back inside `area` if it then passes the edge (never off the screen, never under a bar).
[[nodiscard]] Rect fitted(const Rect& slot, const Size& minimum, const Rect& area) noexcept;

// Whether the person changed a window's size, dragging one of its edges or corners: the opposite ones stayed.
// (A window dragged to a monitor of another scale changes size too, but none of its edges stays.)
[[nodiscard]] bool resized(const Rect& before, const Rect& after, std::int32_t slack) noexcept;

// A window on its way from `from` to `to`, at `t` (0..1): its four edges move together, fast, then settling
// into place, so windows side by side keep the space between them all the way. `to` itself at 1.
[[nodiscard]] Rect slideFrame(const Rect& from, const Rect& to, double t) noexcept;

// The window next to `from` in that direction: of those whose middle lies that way, the nearest
// (along the direction first, then across it). None at the edge.
[[nodiscard]] std::optional<std::size_t> neighbor(std::span<const Rect> rects, std::size_t from,
                                                  Direction direction) noexcept;

} // namespace rmw::tiling
