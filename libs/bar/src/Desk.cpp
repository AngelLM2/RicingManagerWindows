#include "rmw/bar/Desk.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace rmw::bar
{
namespace
{

constexpr double kSide = 156.0;
constexpr double kPull = 10.0; // logical pixels a line is felt from

std::int32_t px(double logical, double scale) noexcept
{
    return static_cast<std::int32_t>(std::lround(logical * scale));
}

Rect moved(Rect rect, std::int32_t dx, std::int32_t dy) noexcept
{
    rect.left += dx;
    rect.right += dx;
    rect.top += dy;
    rect.bottom += dy;
    return rect;
}

Rect inside(const Rect& rect, const Rect& work) noexcept
{
    const auto push = [](std::int32_t from, std::int32_t size, std::int32_t low, std::int32_t high) {
        return std::max(low, std::min(from, high - size)) - from;
    };
    return moved(rect, push(rect.left, rect.width(), work.left, work.right),
                 push(rect.top, rect.height(), work.top, work.bottom));
}

// 0 near the start, 1 around the middle, 2 near the end.
int third(std::int32_t from, std::int32_t to, std::int32_t low, std::int32_t high) noexcept
{
    const double middle = (from + to) / 2.0;
    const double share = high > low ? (middle - low) / (high - low) : 0.0;
    return share < 0.4 ? 0 : share > 0.6 ? 2 : 1;
}

} // namespace

DeskExtent deskExtent(domain::DeskSize size) noexcept
{
    constexpr double kTwo = (2.0 * kSide) + kDeskGap;
    switch (size)
    {
    case domain::DeskSize::Small:
        return {kSide, kSide};
    case domain::DeskSize::Large:
        return {kTwo, kTwo};
    case domain::DeskSize::Medium:
        break;
    }
    return {kTwo, kSide};
}

Rect deskRect(const domain::DeskWidget& widget, const Rect& work, double scale) noexcept
{
    const DeskExtent extent = deskExtent(widget.size);
    const std::int32_t width = px(extent.width, scale);
    const std::int32_t height = px(extent.height, scale);
    const auto at = static_cast<int>(widget.anchor);
    const auto along = [&](int third, std::int32_t size, std::int32_t low, std::int32_t high,
                           std::int32_t offset) {
        return third == 0   ? low + px(offset, scale)
               : third == 2 ? high - px(offset, scale) - size
                            : low + ((high - low - size) / 2) + px(offset, scale);
    };
    Rect rect;
    rect.left = along(at % 3, width, work.left, work.right, widget.x);
    rect.top = along(at / 3, height, work.top, work.bottom, widget.y);
    rect.right = rect.left + width;
    rect.bottom = rect.top + height;
    return inside(rect, work);
}

DeskPlace deskPlaceOf(const Rect& rect, const Rect& work, double scale) noexcept
{
    const int column = third(rect.left, rect.right, work.left, work.right);
    const int row = third(rect.top, rect.bottom, work.top, work.bottom);
    const auto from = [&](int third, std::int32_t low, std::int32_t high, std::int32_t start,
                          std::int32_t end) {
        const double pixels = third == 0   ? start - low
                              : third == 2 ? high - end
                                           : ((start + end) - (low + high)) / 2.0;
        return static_cast<std::int32_t>(std::lround(pixels / scale));
    };
    return {static_cast<domain::DeskAnchor>((row * 3) + column),
            from(column, work.left, work.right, rect.left, rect.right),
            from(row, work.top, work.bottom, rect.top, rect.bottom)};
}

Rect snapped(const Rect& rect, std::span<const Rect> others, const Rect& work, double scale) noexcept
{
    const std::int32_t pull = px(kPull, scale);
    const std::int32_t gap = px(kDeskGap, scale);
    const std::int32_t margin = px(kDeskMargin, scale);
    std::int32_t dx = pull + 1;
    std::int32_t dy = pull + 1;
    const auto feel = [](std::int32_t& best, std::int32_t from, std::int32_t line) {
        best = std::abs(line - from) < std::abs(best) ? line - from : best;
    };
    feel(dx, rect.left, work.left + margin);
    feel(dx, rect.right, work.right - margin);
    feel(dx, (rect.left + rect.right) / 2, (work.left + work.right) / 2);
    feel(dy, rect.top, work.top + margin);
    feel(dy, rect.bottom, work.bottom - margin);
    feel(dy, (rect.top + rect.bottom) / 2, (work.top + work.bottom) / 2);
    for (const Rect& other : others)
    {
        // Only the ones it is next to: a widget at the other end of the screen draws no line.
        const bool beside = rect.top < other.bottom + (3 * gap) && other.top < rect.bottom + (3 * gap);
        const bool under = rect.left < other.right + (3 * gap) && other.left < rect.right + (3 * gap);
        if (beside)
        {
            feel(dx, rect.left, other.right + gap);
            feel(dx, rect.right, other.left - gap);
        }
        if (under)
        {
            feel(dy, rect.top, other.bottom + gap);
            feel(dy, rect.bottom, other.top - gap);
        }
        if (beside || under)
        {
            feel(dx, rect.left, other.left);
            feel(dx, rect.right, other.right);
            feel(dy, rect.top, other.top);
            feel(dy, rect.bottom, other.bottom);
        }
    }
    return moved(rect, std::abs(dx) <= pull ? dx : 0, std::abs(dy) <= pull ? dy : 0);
}

Rect freeDeskRect(domain::DeskSize size, std::span<const Rect> others, const Rect& work,
                  double scale) noexcept
{
    const DeskExtent extent = deskExtent(size);
    const std::int32_t width = px(extent.width, scale);
    const std::int32_t height = px(extent.height, scale);
    const std::int32_t gap = px(kDeskGap, scale);
    const std::int32_t margin = px(kDeskMargin, scale);
    const std::int32_t step = std::max(1, px(kSide + kDeskGap, scale));
    for (std::int32_t left = work.right - margin - width; left >= work.left; left -= step)
    {
        for (std::int32_t top = work.top + margin; top + height <= work.bottom; top += step)
        {
            const Rect rect{left, top, left + width, top + height};
            if (std::ranges::none_of(others, [&](const Rect& other) {
                    return rect.left < other.right + gap && other.left < rect.right + gap &&
                           rect.top < other.bottom + gap && other.top < rect.bottom + gap;
                }))
            {
                return rect;
            }
        }
    }
    const std::int32_t left = work.left + ((work.width() - width) / 2);
    const std::int32_t top = work.top + ((work.height() - height) / 2);
    return {left, top, left + width, top + height};
}

} // namespace rmw::bar
