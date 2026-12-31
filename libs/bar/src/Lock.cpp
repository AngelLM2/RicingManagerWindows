#include "rmw/bar/Lock.hpp"

#include "rmw/bar/Desk.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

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
