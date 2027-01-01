#include "rmw/bar/Lock.hpp"

#include "rmw/bar/Desk.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

namespace rmw::bar
{
namespace
{

constexpr double kLargest = 1.4; // times the size of the desktop's: read from a chair
constexpr double kStep = 0.1;
constexpr int kSteps = 6;          // down to a little under the desktop's own size
constexpr double kEdge = 48.0;     // logical pixels from the edges of the screen
constexpr double kApart = 16.0;    // and from what Windows draws
constexpr double kScreen = 1080.0; // the height the sizes are thought for

std::int32_t px(double length) noexcept
{
    return static_cast<std::int32_t>(std::lround(length));
}

// The cards one under the other, in logical pixels from the column's corner.
struct Column
{
    struct Card
    {
        double left = 0.0;
        double top = 0.0;
        DeskExtent extent;
    };
    std::vector<Card> cards;
    double width = 0.0;
    double height = 0.0;
};

Column columnOf(std::span<const domain::DeskSize> sizes, domain::LockSide side)
{
    Column out;
    out.width = deskExtent(domain::DeskSize::Medium).width;
    std::optional<std::size_t> alone; // a small one with room beside it
    for (const domain::DeskSize size : sizes)
    {
        const DeskExtent extent = deskExtent(size);
        if (size == domain::DeskSize::Small && alone)
        {
            Column::Card& first = out.cards[*alone];
            first.left = 0.0;
            out.cards.push_back({out.width - extent.width, first.top, extent});
            alone.reset();
            continue;
        }
        const double top = out.cards.empty() ? 0.0 : out.height + kDeskGap;
        const double left = side == domain::LockSide::Right ? out.width - extent.width : 0.0;
        out.cards.push_back({left, top, extent});
        out.height = top + extent.height;
        if (size == domain::DeskSize::Small)
        {
            alone = out.cards.size() - 1;
        }
    }
    return out;
}

} // namespace

LockReserve lockReserve(const LockCanvas& canvas) noexcept
{
    const double width = canvas.width;
    const double height = canvas.height;
    LockReserve out;
    if (canvas.windows11)
    {
        const double half = std::min(0.5 * width, 480.0 * canvas.scale) / 2.0;
        out.clock = {px((width / 2.0) - half), 0, px((width / 2.0) + half),
                     px(std::min(0.42 * height, 340.0 * canvas.scale))};
        out.strip = {0, px(height - std::min(0.24 * height, 220.0 * canvas.scale)), canvas.width,
                     canvas.height};
        return out;
    }
    out.clock = {0, px(height - std::min(0.42 * height, 360.0 * canvas.scale)),
                 px(std::min(0.6 * width, 720.0 * canvas.scale)), canvas.height};
    out.strip = {0, px(height - std::min(0.1 * height, 90.0 * canvas.scale)), canvas.width, canvas.height};
    return out;
}

LockLayout lockPlaces(const LockCanvas& canvas, domain::LockSide side,
                      std::span<const domain::DeskSize> sizes)
{
    LockLayout out;
    if (canvas.width <= 0 || canvas.height <= 0 || canvas.scale <= 0.0)
    {
        return out;
    }
    const LockReserve windows = lockReserve(canvas);
    // Large on a large screen, also where Windows is told to draw small.
    const double unit = std::max(canvas.scale, std::min(canvas.width, canvas.height) / kScreen);
    // All of them, a little smaller if it takes that; when not even so, without the last ones.
    for (std::size_t many = sizes.size(); many > 0; --many)
    {
        const Column column = columnOf(sizes.first(many), side);
        for (int step = 0; step < kSteps; ++step)
        {
            const double scale = unit * (kLargest - (kStep * step));
            const std::int32_t edge = px(kEdge * unit);
            const std::int32_t apart = px(kApart * unit);
            const std::int32_t width = px(column.width * scale);
            const std::int32_t height = px(column.height * scale);
            const std::int32_t left = side == domain::LockSide::Right ? canvas.width - edge - width : edge;
            std::int32_t low = edge;
            std::int32_t high = canvas.height - edge;
            for (const Rect& taken : {windows.clock, windows.strip})
            {
                if (left >= taken.right + apart || left + width <= taken.left - apart)
                {
                    continue; // beside it
                }
                if (taken.top + taken.bottom < canvas.height)
                {
                    low = std::max(low, taken.bottom + apart);
                }
                else
                {
                    high = std::min(high, taken.top - apart);
                }
            }
            if (width > canvas.width - (2 * edge) || height > high - low)
            {
                continue;
            }
            const std::int32_t top = std::clamp((canvas.height - height) / 2, low, high - height);
            out.scale = scale;
            for (const Column::Card& card : column.cards)
            {
                const std::int32_t x = left + px(card.left * scale);
                const std::int32_t y = top + px(card.top * scale);
                // (Rounded one by one, a card may be a pixel longer than the column.)
                out.rects.push_back({x, y, std::min(x + px(card.extent.width * scale), left + width),
                                     std::min(y + px(card.extent.height * scale), top + height)});
            }
            return out;
        }
    }
    return out;
}

namespace
{

bool touches(const Rect& a, const Rect& b, std::int32_t apart) noexcept
{
    return a.left < b.right + apart && b.left < a.right + apart && a.top < b.bottom + apart &&
           b.top < a.bottom + apart;
}

// The place nearest to `wanted` where it touches nothing of `taken`, inside of `room`.
Rect nearest(const Rect& wanted, std::span<const Rect> taken, const Rect& room, std::int32_t apart)
{
    const std::int32_t width = wanted.width();
    const std::int32_t height = wanted.height();
    if (width > room.width() || height > room.height())
    {
        return {};
    }
    // It may stay, or stop at a side of something: nothing nearer is free.
    std::vector<std::int32_t> across = {wanted.left, room.left, room.right - width};
    std::vector<std::int32_t> down = {wanted.top, room.top, room.bottom - height};
    for (const Rect& one : taken)
    {
        across.insert(across.end(), {one.left - apart - width, one.right + apart});
        down.insert(down.end(), {one.top - apart - height, one.bottom + apart});
    }
    Rect best;
    double least = 0.0;
    for (const std::int32_t x : across)
    {
        for (const std::int32_t y : down)
        {
            const std::int32_t left = std::clamp(x, room.left, room.right - width);
            const std::int32_t top = std::clamp(y, room.top, room.bottom - height);
            const Rect here{left, top, left + width, top + height};
            const double away = std::hypot(left - wanted.left, top - wanted.top);
            if ((best.empty() || away < least) &&
                std::ranges::none_of(taken, [&](const Rect& one) { return touches(here, one, apart); }))
            {
                best = here;
                least = away;
            }
        }
    }
    return best;
}

} // namespace

LockLayout lockLayout(const LockCanvas& canvas, domain::LockSide side, std::span<const std::string> kinds,
                      std::span<const domain::LockPlace> places)
{
    std::vector<domain::DeskSize> sizes;
    sizes.reserve(kinds.size());
    for (const std::string& kind : kinds)
    {
        sizes.push_back(lockSize(kind));
    }
    LockLayout column = lockPlaces(canvas, side, sizes);
    const auto placeOf = [&](const std::string& kind) {
        return std::ranges::find(places, kind, &domain::LockPlace::kind);
    };
    if (canvas.width <= 0 || canvas.height <= 0 || canvas.scale <= 0.0 ||
        std::ranges::none_of(kinds, [&](const std::string& kind) { return placeOf(kind) != places.end(); }))
    {
        return column;
    }
    const double unit = std::max(canvas.scale, std::min(canvas.width, canvas.height) / kScreen);
    LockLayout out;
    out.scale =
        column.rects.size() == kinds.size() ? column.scale : unit * (kLargest - (kStep * (kSteps - 1)));
    out.rects.resize(kinds.size());
    const std::int32_t edge = px(kApart * unit);
    const Rect room{edge, edge, canvas.width - edge, canvas.height - edge};
    const LockReserve windows = lockReserve(canvas);
    std::vector<Rect> taken = {windows.clock, windows.strip};
    const auto put = [&](std::size_t i, double middleX, double middleY) {
        const DeskExtent extent = deskExtent(sizes[i]);
        const std::int32_t width = px(extent.width * out.scale);
        const std::int32_t height = px(extent.height * out.scale);
        const std::int32_t left = px(middleX - (width / 2.0));
        const std::int32_t top = px(middleY - (height / 2.0));
        out.rects[i] = nearest({left, top, left + width, top + height}, taken, room, edge / 2);
        if (!out.rects[i].empty())
        {
            taken.push_back(out.rects[i]);
        }
    };
    // The first of them has its place; the next make room.
    for (const domain::LockPlace& place : places)
    {
        const auto kind = std::ranges::find(kinds, place.kind);
        const auto i = static_cast<std::size_t>(kind - kinds.begin());
        if (kind != kinds.end() && out.rects[i].empty())
        {
            put(i, place.x * canvas.width, place.y * canvas.height);
        }
    }
    for (std::size_t i = 0; i < kinds.size(); ++i)
    {
        if (placeOf(kinds[i]) == places.end())
        {
            const bool there = i < column.rects.size();
            const Rect at = there ? column.rects[i] : Rect{};
            put(i,
                there ? (at.left + at.right) / 2.0
                      : canvas.width * (side == domain::LockSide::Left ? 0.15 : 0.85),
                there ? (at.top + at.bottom) / 2.0 : canvas.height / 2.0);
        }
    }
    return out;
}

domain::DeskSize lockSize(std::string_view kind) noexcept
{
    return kind == "moon" || kind == "countdown" ? domain::DeskSize::Small : domain::DeskSize::Medium;
}

void layOver(std::span<std::uint8_t> bgr, std::int32_t pictureWidth, std::int32_t pictureHeight,
             std::span<const std::uint32_t> card, std::int32_t width, std::int32_t left,
             std::int32_t top) noexcept
{
    if (width <= 0 || pictureWidth <= 0 || pictureHeight <= 0 ||
        bgr.size() < static_cast<std::size_t>(pictureWidth) * static_cast<std::size_t>(pictureHeight) * 3)
    {
        return;
    }
    const auto height = static_cast<std::int32_t>(card.size() / static_cast<std::size_t>(width));
    for (std::int32_t y = std::max(0, -top); y < height && top + y < pictureHeight; ++y)
    {
        for (std::int32_t x = std::max(0, -left); x < width && left + x < pictureWidth; ++x)
        {
            const std::uint32_t pixel = card[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                                             static_cast<std::size_t>(x)];
            const std::uint32_t through = 255U - (pixel >> 24U);
            const std::size_t at =
                ((static_cast<std::size_t>(top + y) * static_cast<std::size_t>(pictureWidth)) +
                 static_cast<std::size_t>(left + x)) *
                3;
            const auto over = [&](std::size_t channel, unsigned shift) {
                const std::uint32_t under = bgr[at + channel];
                const std::uint32_t sum = ((pixel >> shift) & 0xFFU) + (((under * through) + 127U) / 255U);
                bgr[at + channel] = static_cast<std::uint8_t>(std::min(sum, 255U));
            };
            over(0, 0U);
            over(1, 8U);
            over(2, 16U);
        }
    }
}

} // namespace rmw::bar
