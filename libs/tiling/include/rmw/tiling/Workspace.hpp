#pragma once

#include "rmw/tiling/Layout.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace rmw::tiling
{

using WindowId = std::uint64_t; // an HWND, as a number

// The windows of one workspace and how they are laid out (M13), without Windows: which ones, in
// what order, which has the focus, which float, the layout. The tiler tells it what happens and
// asks it where everything goes.
class Workspace
{
public:
    explicit Workspace(LayoutKind layout = LayoutKind::Dwindle) noexcept
        : m_layout(layout)
    {
    }

    // A new window: after the others (the newest), with the focus. One that only stepped out (minimized) and
    // comes back finds the place it had.
    void add(WindowId window, bool floating = false);
    // False when it was not here. `comesBack`: its place is remembered.
    bool remove(WindowId window, bool comesBack = false);
    [[nodiscard]] bool contains(WindowId window) const noexcept;
    [[nodiscard]] bool empty() const noexcept { return m_windows.empty(); }
    // Every window, the floating ones too, oldest first.
    [[nodiscard]] std::span<const WindowId> windows() const noexcept { return m_windows; }

    void focus(WindowId window) noexcept; // only one of ours
    [[nodiscard]] std::optional<WindowId> focused() const noexcept { return m_focused; }

    // A floating window is left where it is (a dialog, a picture-in-picture...).
    void toggleFloating(WindowId window);
    [[nodiscard]] bool floating(WindowId window) const noexcept;

    [[nodiscard]] LayoutKind layout() const noexcept { return m_monocle ? LayoutKind::Monocle : m_layout; }
    void setLayout(LayoutKind layout) noexcept;
    void cycleLayout() noexcept;
    // Monocle and back to what it was: "full screen" for the focused window.
    void toggleMonocle() noexcept { m_monocle = !m_monocle; }
    [[nodiscard]] bool monocle() const noexcept { return m_monocle; }

    // The tiled windows (not floating), in order.
    [[nodiscard]] std::vector<WindowId> tiled() const;
    // Where each tiled window goes in `area`.
    [[nodiscard]] std::vector<std::pair<WindowId, Rect>> placements(const Rect& area,
                                                                    const LayoutOptions& options) const;
    // The tiled window next to `window` that way, as they are placed now.
    [[nodiscard]] std::optional<WindowId> neighborOf(WindowId window, Direction direction, const Rect& area,
                                                     const LayoutOptions& options) const;
    // `window` and its neighbor that way trade places. False when there is none.
    bool exchange(WindowId window, Direction direction, const Rect& area, const LayoutOptions& options);
    // `a` and `b` trade places (a window dragged onto another).
    bool exchange(WindowId a, WindowId b);
    // `window` becomes the first (MasterStack's master).
    void promote(WindowId window);

    // The person pulled edges of `window`, from `before` to `after`: those beside it give or take the room,
    // and it stays so while the layout is the same. False when nothing changes (an edge of the screen).
    bool resize(WindowId window, const Rect& before, const Rect& after, const Rect& area,
                const LayoutOptions& options);
    // `window`, let go of over `target`, goes beside it.
    bool dock(WindowId window, WindowId target, Direction side, const Rect& area,
              const LayoutOptions& options);
    // The person changed the arrangement; back to the layout's own.
    [[nodiscard]] bool changed() const noexcept { return m_changed.has_value(); }
    void straighten() noexcept { m_changed.reset(); }

private:
    // The minimums of `windows` from the options, in order (empty when none is known).
    [[nodiscard]] static std::vector<Size> minimumsOf(std::span<const WindowId> windows,
                                                      const LayoutOptions& options);

    // The arrangement now: the person's, or the layout's. `count`: the tiled windows.
    [[nodiscard]] domain::SplitNode splits(std::size_t count, const Rect& area, const LayoutOptions& options,
                                           std::span<const Size> minimums) const;
    [[nodiscard]] std::vector<Rect> rectsOf(std::span<const WindowId> windows, const Rect& area,
                                            const LayoutOptions& options) const;
    // Which one is open in an accordion: the one in focus.
    [[nodiscard]] LayoutOptions withFocus(std::span<const WindowId> windows, LayoutOptions options) const;
    // One more tiled window (the last), or one less, in the person's arrangement.
    void tiledCame();
    void tiledWent(std::size_t index);

    // The layout as the person changed it, for as many windows as are tiled; in `m_changedArea`.
    std::optional<domain::SplitNode> m_changed;
    Rect m_changedArea;
    // One that stepped out, and how things were: the same again when it comes back and nobody else came or
    // went.
    struct SteppedOut
    {
        WindowId window = 0;
        std::size_t at = 0;
        std::optional<domain::SplitNode> changed;
        std::vector<WindowId> tiled;
    };
    std::vector<SteppedOut> m_steppedOut;

    std::vector<WindowId> m_windows; // oldest first
    std::vector<WindowId> m_floating;
    std::optional<WindowId> m_focused;
    LayoutKind m_layout;
    bool m_monocle = false;
};

} // namespace rmw::tiling
