#include "rmw/bar/Desk.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <optional>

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

DeskExtent deskExtent(const domain::DeskWidget& widget) noexcept
{
    DeskExtent extent = deskExtent(widget.size);
    if (!widget.width && !widget.height)
    {
        return extent;
    }
    const DeskLimits limits = deskLimits(widget.kind);
    extent.width =
        std::clamp(widget.width ? *widget.width : extent.width, limits.least.width, limits.most.width);
    extent.height =
        std::clamp(widget.height ? *widget.height : extent.height, limits.least.height, limits.most.height);
    if (limits.square)
    {
        extent.width = extent.height = std::min(extent.width, extent.height);
    }
    return extent;
}

bool deskIsList(std::string_view kind) noexcept
{
    return kind == "tasks" || kind == "habits" || kind == "note";
}

DeskLimits deskLimits(std::string_view kind) noexcept
{
    constexpr double kWide = 656.0; // four small ones and the space between them
    constexpr double kTall = 4'000.0; // as high as the screen
    constexpr double kTwo = (2.0 * kSide) + kDeskGap;
    constexpr double kClassic = 500.0;
    const DeskExtent least{kSide, kSide};
    if (deskIsList(kind))
    {
        return {least, {kWide, kTall}, false};
    }
    if (kind == "photos")
    {
        return {least, {kWide, kWide}, false};
    }
    if (kind == "water" || kind == "moon" || kind == "eyes")
    {
        return {least, {kTwo, kTwo}, true};
    }
    return {least, {kClassic, kClassic}, false};
}

DeskFit deskFit(std::string_view kind, const DeskExtent& extent) noexcept
{
    constexpr double kTwo = (2.0 * kSide) + kDeskGap;
    constexpr double kShrinks = 0.8; // smaller than that its words are too small to read
    const double across = extent.width / kTwo;
    const double down = extent.height / kTwo;
    DeskFit out;
    out.layout = across < kShrinks ? domain::DeskSize::Small
                 : down < kShrinks ? domain::DeskSize::Medium
                                   : domain::DeskSize::Large;
    if (deskIsList(kind) || kind == "photos")
    {
        return out;
    }
    const DeskExtent own = deskExtent(out.layout);
    out.zoom = std::min(extent.width / own.width, extent.height / own.height);
    return out;
}

domain::DeskSize nearestDeskSize(const DeskExtent& extent) noexcept
{
    domain::DeskSize best = domain::DeskSize::Medium;
    double nearest = 1e9;
    for (const auto size : {domain::DeskSize::Medium, domain::DeskSize::Small, domain::DeskSize::Large})
    {
        const DeskExtent own = deskExtent(size);
        const double across = std::log(extent.width / own.width);
        const double down = std::log(extent.height / own.height);
        if (const double away = (across * across) + (down * down); away < nearest)
        {
            nearest = away;
            best = size;
        }
    }
    return best;
}

unsigned deskEdgesAt(const Rect& rect, std::int32_t x, std::int32_t y, double scale) noexcept
{
    if (x < rect.left || x >= rect.right || y < rect.top || y >= rect.bottom)
    {
        return 0;
    }
    const std::int32_t band = px(kDeskEdgeBand, scale);
    const std::int32_t corner = px(kDeskCornerBand, scale);
    const auto sides = [&](std::int32_t near) {
        return (x - rect.left < near     ? unsigned{DeskEdgeLeft}
                : rect.right - x <= near ? unsigned{DeskEdgeRight}
                                         : 0U) |
               (y - rect.top < near       ? unsigned{DeskEdgeTop}
                : rect.bottom - y <= near ? unsigned{DeskEdgeBottom}
                                          : 0U);
    };
    const unsigned wide = sides(corner);
    const bool both = (wide & (DeskEdgeLeft | DeskEdgeRight)) != 0 && (wide & (DeskEdgeTop | DeskEdgeBottom)) != 0;
    return both ? wide : sides(band);
}

Rect stretched(const Rect& from, unsigned edges, std::int32_t dx, std::int32_t dy, std::string_view kind,
               std::span<const Rect> others, const Rect& work, double scale) noexcept
{
    const DeskLimits limits = deskLimits(kind);
    const std::int32_t pull = px(kPull, scale);
    const std::int32_t gap = px(kDeskGap, scale);
    const std::int32_t margin = px(kDeskMargin, scale);
    const bool across = (edges & (DeskEdgeLeft | DeskEdgeRight)) != 0;
    const bool down = (edges & (DeskEdgeTop | DeskEdgeBottom)) != 0;
    // One direction at a time. `stays`: the edge that does; `sign`: where the other one is from there.
    struct Way
    {
        std::int32_t stays = 0;
        std::int32_t sign = 1;
        double wanted = 0.0; // how long it would be, pixels
        double least = 0.0;
        double most = 0.0;
        double off = 0.0; // to the nearest line
    };
    const auto wayOf = [&](bool horizontal) {
        const bool first = (edges & (horizontal ? DeskEdgeLeft : DeskEdgeTop)) != 0;
        const std::int32_t low = horizontal ? from.left : from.top;
        const std::int32_t high = horizontal ? from.right : from.bottom;
        const std::int32_t by = horizontal ? dx : dy;
        const std::int32_t start = horizontal ? work.left : work.top;
        const std::int32_t end = horizontal ? work.right : work.bottom;
        Way way;
        way.stays = first ? high : low;
        way.sign = first ? -1 : 1;
        way.wanted = (high - low) + (way.sign * by);
        way.least = (horizontal ? limits.least.width : limits.least.height) * scale;
        // As far as the screen goes. (One that is out of it already is not pushed by being touched.)
        const double room = std::max(first ? high - start : end - low, high - low);
        way.most = std::max(way.least,
                            std::min((horizontal ? limits.most.width : limits.most.height) * scale, room));
        way.off = pull + 1;
        const double edge = way.stays + (way.sign * way.wanted);
        const auto feel = [&way, edge](double line) {
            way.off = std::abs(line - edge) < std::abs(way.off) ? (line - edge) * way.sign : way.off;
        };
        for (const auto size : {domain::DeskSize::Small, domain::DeskSize::Large})
        {
            feel(way.stays + (way.sign * px(deskExtent(size).width, scale)));
        }
        feel(first ? start + margin : end - margin);
        for (const Rect& other : others)
        {
            const std::int32_t otherLow = horizontal ? other.left : other.top;
            const std::int32_t otherHigh = horizontal ? other.right : other.bottom;
            // Only the ones it is next to, as when it is moved.
            const bool rows = from.top < other.bottom + (3 * gap) && other.top < from.bottom + (3 * gap);
            const bool columns = from.left < other.right + (3 * gap) && other.left < from.right + (3 * gap);
            if (horizontal ? rows : columns)
            {
                feel(first ? otherHigh + gap : otherLow - gap);
            }
            if (rows || columns)
            {
                feel(first ? otherLow : otherHigh);
            }
        }
        return way;
    };
    // To a whole logical pixel, which is what is written: let go of, it does not jump.
    const auto whole = [scale](double pixels) { return px(std::round(pixels / scale), scale); };
    const auto lengthOf = [&](const Way& way, double off) {
        const double length = std::abs(off) <= pull ? way.wanted + off : way.wanted;
        const double least = std::ceil((way.least / scale) - 1e-6);
        const double most = std::max(least, std::floor((way.most / scale) + 1e-6));
        return whole(std::clamp(length / scale, least, most) * scale);
    };
    std::int32_t width = from.width();
    std::int32_t height = from.height();
    if (limits.square && (across || down))
    {
        const Way x = wayOf(true);
        const Way y = wayOf(false);
        Way way = !down || (across && x.wanted >= y.wanted) ? x : y;
        way.most = across && down ? std::min(x.most, y.most)
                                  : std::min(way.most, static_cast<double>(std::min(work.width(), work.height())));
        width = height = lengthOf(way, way.off);
    }
    else
    {
        if (across)
        {
            const Way way = wayOf(true);
            width = lengthOf(way, way.off);
        }
        if (down)
        {
            const Way way = wayOf(false);
            height = lengthOf(way, way.off);
        }
    }
    Rect out = from;
    if ((edges & DeskEdgeLeft) != 0)
    {
        out.left = out.right - width;
    }
    else
    {
        out.right = out.left + width;
    }
    if ((edges & DeskEdgeTop) != 0)
    {
        out.top = out.bottom - height;
    }
    else
    {
        out.bottom = out.top + height;
    }
    // A square pulled by one edge grows along the other way too: it stays on the screen.
    if (limits.square && !down)
    {
        out = moved(out, 0, std::min(0, work.bottom - out.bottom));
    }
    if (limits.square && !across)
    {
        out = moved(out, std::min(0, work.right - out.right), 0);
    }
    return out;
}

void setDeskExtent(domain::DeskWidget& widget, const Rect& rect, double scale) noexcept
{
    const auto width = static_cast<std::int32_t>(std::lround(rect.width() / scale));
    const auto height = static_cast<std::int32_t>(std::lround(rect.height() / scale));
    const DeskExtent extent{static_cast<double>(width), static_cast<double>(height)};
    widget.size = nearestDeskSize(extent);
    widget.width.reset();
    widget.height.reset();
    if (extent != deskExtent(widget.size))
    {
        widget.width = width;
        widget.height = height;
    }
}

Rect deskRect(const domain::DeskWidget& widget, const Rect& work, double scale) noexcept
{
    const DeskExtent extent = deskExtent(widget);
    const bool own = widget.width || widget.height;
    // Stretched on a larger screen: no larger than this one.
    const std::int32_t width =
        own ? std::min(px(extent.width, scale), work.width()) : px(extent.width, scale);
    const std::int32_t height =
        own ? std::min(px(extent.height, scale), work.height()) : px(extent.height, scale);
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
