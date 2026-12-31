#include "rmw/tiling/Workspace.hpp"

#include <algorithm>

namespace rmw::tiling
{
namespace
{

constexpr std::size_t kMostSteppedOut = 32;

} // namespace

void Workspace::add(WindowId window, bool floating)
{
    if (!contains(window))
    {
        m_windows.push_back(window);
        if (floating)
        {
            m_floating.push_back(window);
        }
        else
        {
            tiledCame();
        }
        // It only stepped out: into the place it had, the others in theirs. (The places stay as they are;
        // who is in which changes.)
        const auto was = std::ranges::find(m_steppedOut, window, &SteppedOut::window);
        if (was != m_steppedOut.end())
        {
            const auto to = static_cast<std::ptrdiff_t>(std::min(was->at, m_windows.size() - 1));
            std::rotate(m_windows.begin() + to, m_windows.end() - 1, m_windows.end());
            if (was->changed && was->tiled == tiled())
            {
                m_changed = std::move(was->changed); // as the person had arranged them
            }
            m_steppedOut.erase(was);
        }
    }
    m_focused = window;
}

bool Workspace::remove(WindowId window, bool comesBack)
{
    std::erase_if(m_steppedOut, [window](const auto& out) { return out.window == window; });
    const auto at = std::ranges::find(m_windows, window);
    const bool removed = at != m_windows.end();
    if (removed)
    {
        if (comesBack)
        {
            m_steppedOut.push_back(
                {window, static_cast<std::size_t>(at - m_windows.begin()), m_changed, tiled()});
            if (m_steppedOut.size() > kMostSteppedOut)
            {
                m_steppedOut.erase(m_steppedOut.begin());
            }
        }
        if (!floating(window))
        {
            const auto windows = tiled();
            tiledWent(static_cast<std::size_t>(std::ranges::find(windows, window) - windows.begin()));
        }
        m_windows.erase(at);
    }
    std::erase(m_floating, window);
    if (m_focused == window)
    {
        m_focused = m_windows.empty() ? std::nullopt : std::optional(m_windows.back());
    }
    return removed;
}

bool Workspace::contains(WindowId window) const noexcept
{
    return std::ranges::find(m_windows, window) != m_windows.end();
}

void Workspace::focus(WindowId window) noexcept
{
    if (contains(window))
    {
        m_focused = window;
    }
}

void Workspace::toggleFloating(WindowId window)
{
    if (!contains(window))
    {
        return;
    }
    if (!floating(window))
    {
        const auto windows = tiled();
        tiledWent(static_cast<std::size_t>(std::ranges::find(windows, window) - windows.begin()));
        m_floating.push_back(window);
        return;
    }
    std::erase(m_floating, window);
    if (m_changed)
    {
        // In what the person arranged, one that comes back comes last, as a new one does.
        const auto at = std::ranges::find(m_windows, window);
        std::rotate(at, at + 1, m_windows.end());
        tiledCame();
    }
}

bool Workspace::floating(WindowId window) const noexcept
{
    return std::ranges::find(m_floating, window) != m_floating.end();
}

void Workspace::setLayout(LayoutKind layout) noexcept
{
    m_layout = layout;
    m_monocle = false;
    straighten();
}

void Workspace::cycleLayout() noexcept
{
    m_layout = nextLayout(m_layout);
    m_monocle = false;
    straighten();
}

std::vector<WindowId> Workspace::tiled() const
{
    std::vector<WindowId> out;
    out.reserve(m_windows.size());
    for (const WindowId window : m_windows)
    {
        if (!floating(window))
        {
            out.push_back(window);
        }
    }
    return out;
}

std::vector<Rect> Workspace::rectsOf(std::span<const WindowId> windows, const Rect& area,
                                     const LayoutOptions& options) const
{
    const auto minimums = minimumsOf(windows, options);
    if (m_changed && !m_monocle && m_layout != LayoutKind::Floating &&
        domain::placesOf(*m_changed) == windows.size())
    {
        return arrange(*m_changed, area, windows.size(), options, minimums);
    }
    return arrange(layout(), area, windows.size(), options, minimums);
}

std::vector<Size> Workspace::minimumsOf(std::span<const WindowId> windows, const LayoutOptions& options)
{
    std::vector<Size> out;
    if (options.minimums == nullptr || options.minimums->empty())
    {
        return out;
    }
    out.reserve(windows.size());
    for (const WindowId window : windows)
    {
        const auto found = options.minimums->find(window);
        out.push_back(found != options.minimums->end() ? found->second : Size{});
    }
    return out;
}

LayoutOptions Workspace::withFocus(std::span<const WindowId> windows, LayoutOptions options) const
{
    const auto at = m_focused ? std::ranges::find(windows, *m_focused) : windows.end();
    options.focused = at != windows.end() ? static_cast<std::size_t>(at - windows.begin()) : 0;
    return options;
}

domain::SplitNode Workspace::splits(std::size_t count, const Rect& area, const LayoutOptions& options,
                                    std::span<const Size> minimums) const
{
    return m_changed && domain::placesOf(*m_changed) == count
               ? *m_changed
               : splitsOf(m_layout, area, count, options, minimums);
}

void Workspace::tiledCame()
{
    // (The new one is in the list already.)
    if (m_changed && (domain::placesOf(*m_changed) + 1 != tiled().size() ||
                      !addPlace(*m_changed, m_layout, m_changedArea)))
    {
        straighten();
    }
}

void Workspace::tiledWent(std::size_t index)
{
    if (!m_changed)
    {
        return;
    }
    if (domain::placesOf(*m_changed) < 2 || index >= domain::placesOf(*m_changed))
    {
        straighten();
        return;
    }
    dropPlace(*m_changed, index);
}

bool Workspace::resize(WindowId window, const Rect& before, const Rect& after, const Rect& area,
                       const LayoutOptions& given)
{
    const auto windows = tiled();
    const auto at = std::ranges::find(windows, window);
    // One in the whole area has nobody beside it; the accordion opens and closes by itself.
    if (at == windows.end() || windows.size() < 2 || layout() == LayoutKind::Monocle ||
        layout() == LayoutKind::Floating || layout() == LayoutKind::Accordion)
    {
        return false;
    }
    const LayoutOptions options = withFocus(windows, given);
    const auto minimums = minimumsOf(windows, options);
    domain::SplitNode now = splits(windows.size(), area, options, minimums);
    const auto place = static_cast<std::size_t>(at - windows.begin());
    bool pulled = false;
    for (const auto& [edge, by] : {std::pair{Direction::Left, before.left - after.left},
                                   std::pair{Direction::Right, after.right - before.right},
                                   std::pair{Direction::Up, before.top - after.top},
                                   std::pair{Direction::Down, after.bottom - before.bottom}})
    {
        pulled = pull(now, area, options, minimums, place, edge, by) || pulled;
    }
    if (pulled)
    {
        m_changed = std::move(now);
        m_changedArea = area;
    }
    return pulled;
}

bool Workspace::dock(WindowId window, WindowId target, Direction side, const Rect& area,
                     const LayoutOptions& given)
{
    const auto windows = tiled();
    const auto from = std::ranges::find(windows, window);
    const auto to = std::ranges::find(windows, target);
    if (from == windows.end() || to == windows.end() || from == to || layout() == LayoutKind::Monocle ||
        layout() == LayoutKind::Floating || layout() == LayoutKind::Accordion)
    {
        return false;
    }
    const LayoutOptions options = withFocus(windows, given);
    domain::SplitNode now = splits(windows.size(), area, options, minimumsOf(windows, options));
    if (!tiling::dock(now, static_cast<std::size_t>(from - windows.begin()),
                      static_cast<std::size_t>(to - windows.begin()), side))
    {
        return false;
    }
    m_changed = std::move(now);
    m_changedArea = area;
    return true;
}

std::vector<std::pair<WindowId, Rect>> Workspace::placements(const Rect& area,
                                                             const LayoutOptions& given) const
{
    const auto windows = tiled();
    const LayoutOptions options = withFocus(windows, given);
    const auto rects = rectsOf(windows, area, options);
    std::vector<std::pair<WindowId, Rect>> out;
    out.reserve(rects.size());
    for (std::size_t i = 0; i < rects.size(); ++i)
    {
        out.emplace_back(windows[i], rects[i]);
    }
    return out;
}

std::optional<WindowId> Workspace::neighborOf(WindowId window, Direction direction, const Rect& area,
                                              const LayoutOptions& options) const
{
    const auto windows = tiled();
    const auto at = std::ranges::find(windows, window);
    if (at == windows.end())
    {
        return std::nullopt;
    }
    const auto index = static_cast<std::size_t>(at - windows.begin());
    if (layout() == LayoutKind::Monocle)
    {
        // One window shows at a time: left/up is the one before, right/down the one after.
        const bool back = direction == Direction::Left || direction == Direction::Up;
        if (back ? index == 0 : index + 1 >= windows.size())
        {
            return std::nullopt;
        }
        return windows[back ? index - 1 : index + 1];
    }
    const auto rects = rectsOf(windows, area, withFocus(windows, options));
    if (const auto next = tiling::neighbor(rects, index, direction))
    {
        return windows[*next];
    }
    return std::nullopt;
}

bool Workspace::exchange(WindowId window, Direction direction, const Rect& area, const LayoutOptions& options)
{
    const auto other = neighborOf(window, direction, area, options);
    return other && exchange(window, *other);
}

bool Workspace::exchange(WindowId a, WindowId b)
{
    const auto first = std::ranges::find(m_windows, a);
    const auto second = std::ranges::find(m_windows, b);
    if (first == m_windows.end() || second == m_windows.end() || first == second)
    {
        return false;
    }
    std::iter_swap(first, second);
    return true;
}

void Workspace::promote(WindowId window)
{
    const auto at = std::ranges::find(m_windows, window);
    if (at != m_windows.end())
    {
        std::rotate(m_windows.begin(), at, at + 1);
    }
}

} // namespace rmw::tiling
