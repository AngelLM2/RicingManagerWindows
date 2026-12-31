#include "Panel.hpp"

#include <algorithm>
#include <cmath>

namespace rmw::barapp
{
namespace
{

// A step from 0 to 1 as a blur of `sigma` leaves it, `x` pixels after it.
double blurredStep(double x, double sigma) noexcept
{
    return 0.5 * (1.0 + std::erf(x / (sigma * std::sqrt(2.0))));
}

// The blurred shade of a bar from `from` to `to`, at the middle of each of `count` pixels.
std::vector<float> blurredSpan(std::uint32_t count, double from, double to, double sigma)
{
    std::vector<float> out(count);
    for (std::uint32_t i = 0; i < count; ++i)
    {
        const double at = i + 0.5;
        out[i] = static_cast<float>(blurredStep(at - from, sigma) - blurredStep(at - to, sigma));
    }
    return out;
}

} // namespace

double roundedCover(double x, double y, double width, double height, double radius) noexcept
{
    radius = std::min({radius, width / 2.0, height / 2.0});
    const double middleX = width / 2.0;
    const double middleY = height / 2.0;
    const double dx = std::abs(x + 0.5 - middleX) - (middleX - radius);
    const double dy = std::abs(y + 0.5 - middleY) - (middleY - radius);
    if (dx <= 0.0 || dy <= 0.0 || radius <= 0.0)
    {
        return dx > radius || dy > radius ? 0.0 : 1.0;
    }
    return std::clamp(radius + 0.5 - std::hypot(dx, dy), 0.0, 1.0);
}

void PanelFrame::resize(std::uint32_t width, std::uint32_t height, std::uint32_t factor,
                        const PanelShape& shape)
{
    factor = std::max<std::uint32_t>(1, factor);
    if (width != m_width || height != m_height || factor != m_factor || m_drawn.empty())
    {
        // Kept otherwise: Slint draws only what changed since the last time over what is there.
        m_drawn.assign(std::size_t{width} * factor * height * factor, {});
    }
    m_width = width;
    m_height = height;
    m_factor = factor;
    m_shape = shape;
    m_margin = static_cast<std::uint32_t>(std::max(0, shape.margin));
    m_shadowX.clear();
    m_shadowY.clear();
    if (m_margin > 0 && shape.shadow > 0.0 && width > 0 && height > 0)
    {
        // It falls a little below the panel, and is gone before the window's edge.
        const double sigma = m_margin / 2.9;
        const double down = m_margin * 0.22;
        const double from = m_margin;
        m_shadowX = blurredSpan(outerWidth(), from, from + width, sigma);
        m_shadowY = blurredSpan(outerHeight(), from + down, from + down + height, sigma);
    }
}

double PanelFrame::shadowAt(std::uint32_t x, std::uint32_t y) const noexcept
{
    return m_shadowX.empty() ? 0.0 : static_cast<double>(m_shadowX[x]) * m_shadowY[y] * m_shape.shadow;
}

void PanelFrame::compose(std::span<std::uint32_t> out, const Region& region) const
{
    if (m_drawn.empty() || out.size() < std::size_t{outerWidth()} * outerHeight())
    {
        return;
    }
    const std::uint32_t fromX = region.x / m_factor;
    const std::uint32_t fromY = region.y / m_factor;
    const std::uint32_t toX = std::min(m_width, (region.x + region.width + m_factor - 1) / m_factor);
    const std::uint32_t toY = std::min(m_height, (region.y + region.height + m_factor - 1) / m_factor);
    const std::uint32_t area = m_factor * m_factor;
    const std::size_t rowOfDrawn = stride();
    const auto corner = static_cast<std::uint32_t>(std::ceil(std::max(0.0, m_shape.radius)));
    const auto solid = static_cast<std::uint32_t>(std::lround(std::clamp(m_shape.opacity, 0.0, 1.0) * 255.0));
    for (std::uint32_t y = fromY; y < toY; ++y)
    {
        const std::size_t outRow = (std::size_t{y} + m_margin) * outerWidth();
        const bool cornerRow = y < corner || y + corner >= m_height;
        for (std::uint32_t x = fromX; x < toX; ++x)
        {
            std::uint32_t r = 0;
            std::uint32_t g = 0;
            std::uint32_t b = 0;
            for (std::uint32_t dy = 0; dy < m_factor; ++dy)
            {
                std::size_t at =
                    (((std::size_t{y} * m_factor) + dy) * rowOfDrawn) + (std::size_t{x} * m_factor);
                for (std::uint32_t dx = 0; dx < m_factor; ++dx, ++at)
                {
                    const slint::Rgb8Pixel& p = m_drawn[at];
                    r += p.r;
                    g += p.g;
                    b += p.b;
                }
            }
            r = (r + (area / 2)) / area;
            g = (g + (area / 2)) / area;
            b = (b + (area / 2)) / area;
            std::uint32_t alpha = solid;
            if (cornerRow && (x < corner || x + corner >= m_width))
            {
                alpha = static_cast<std::uint32_t>(
                    std::lround(solid * roundedCover(x, y, m_width, m_height, m_shape.radius)));
            }
            if (alpha != 255)
            {
                r = ((r * alpha) + 127) / 255;
                g = ((g * alpha) + 127) / 255;
                b = ((b * alpha) + 127) / 255;
                const double under = shadowAt(x + m_margin, y + m_margin) * (255.0 - alpha);
                alpha = std::min<std::uint32_t>(255, alpha + static_cast<std::uint32_t>(std::lround(under)));
            }
            out[outRow + m_margin + x] = (alpha << 24U) | (r << 16U) | (g << 8U) | b;
        }
    }
}

void PanelFrame::composeAll(std::span<std::uint32_t> out) const
{
    if (m_drawn.empty() || out.size() < std::size_t{outerWidth()} * outerHeight())
    {
        return;
    }
    if (m_margin > 0)
    {
        for (std::uint32_t y = 0; y < outerHeight(); ++y)
        {
            for (std::uint32_t x = 0; x < outerWidth(); ++x)
            {
                out[(std::size_t{y} * outerWidth()) + x] =
                    static_cast<std::uint32_t>(std::lround(shadowAt(x, y) * 255.0)) << 24U;
            }
        }
    }
    compose(out, {0, 0, m_width * m_factor, m_height * m_factor});
}

void CropFrame::resize(std::uint32_t width, std::uint32_t height, std::uint32_t factor)
{
    factor = std::max<std::uint32_t>(1, factor);
    if (width == m_width && height == m_height && factor == m_factor && !m_drawn.empty())
    {
        return;
    }
    m_width = width;
    m_height = height;
    m_factor = factor;
    m_drawn.assign(std::size_t{width} * factor * height * factor, {});
    m_pixels.assign(std::size_t{width} * height, 0xFF000000U);
}

void CropFrame::painted(const PanelFrame::Region& region)
{
    const std::uint32_t area = m_factor * m_factor;
    const std::uint32_t toX = std::min(m_width, (region.x + region.width + m_factor - 1) / m_factor);
    const std::uint32_t toY = std::min(m_height, (region.y + region.height + m_factor - 1) / m_factor);
    for (std::uint32_t y = region.y / m_factor; y < toY; ++y)
    {
        for (std::uint32_t x = region.x / m_factor; x < toX; ++x)
        {
            std::uint32_t r = area / 2;
            std::uint32_t g = area / 2;
            std::uint32_t b = area / 2;
            for (std::uint32_t dy = 0; dy < m_factor; ++dy)
            {
                const std::size_t row =
                    (((std::size_t{y} * m_factor) + dy) * stride()) + (std::size_t{x} * m_factor);
                for (std::uint32_t dx = 0; dx < m_factor; ++dx)
                {
                    const slint::Rgb8Pixel& p = m_drawn[row + dx];
                    r += p.r;
                    g += p.g;
                    b += p.b;
                }
            }
            m_pixels[(std::size_t{y} * m_width) + x] =
                0xFF000000U | ((r / area) << 16U) | ((g / area) << 8U) | (b / area);
        }
    }
}

void CropFrame::compose(std::span<std::uint32_t> out, std::uint32_t width, std::uint32_t height,
                        std::int32_t atX, std::int32_t atY, const Shape& shape) const
{
    if (out.size() < std::size_t{width} * height || m_pixels.empty())
    {
        return;
    }
    const double left = shape.left + atX;
    const double top = shape.top + atY;
    const double radius = std::min({shape.radius, shape.width / 2.0, shape.height / 2.0});
    const double middleX = left + (shape.width / 2.0);
    // A cut-out goes on over the edge: only its lower corners are round.
    const double over = shape.ears > 0.0 ? (radius * 2.0) + 2.0 : 0.0;
    const double middleY = top + ((shape.height - over) / 2.0);
    const double halfHeight = (shape.height + over) / 2.0;
    const double right = left + shape.width;
    const double ears = std::min(shape.ears, std::max(0.0, (top + shape.height - shape.edge) * 0.8));
    const auto distance = [&](double x, double y) {
        const double dx = std::abs(x - middleX) - ((shape.width / 2.0) - radius);
        const double dy = std::abs(y - middleY) - (halfHeight - radius);
        const double body = dx > 0.0 && dy > 0.0 ? std::hypot(dx, dy) - radius : std::max(dx, dy) - radius;
        if (shape.ears <= 0.0)
        {
            return body;
        }
        double away = std::max(body, shape.edge - y);
        const double beside = x < left ? left - x : x - right; // from its side
        const double down = y - shape.edge;
        if (ears > 0.5 && beside > 0.0 && beside < ears + 1.0 && down > -1.0 && down < ears + 1.0)
        {
            // The corner between the edge and its side, filled up to a quarter of a circle.
            const double ear = ears - std::hypot(std::max(0.0, ears - beside), std::max(0.0, ears - down));
            away = std::min(away, std::max(ear, shape.edge - y));
        }
        return away;
    };
    std::vector<float> shadowX;
    std::vector<float> shadowY;
    if (shape.shadow > 0.0 && shape.spread > 0.0)
    {
        const double sigma = shape.spread / 2.9;
        const double down = shape.spread * 0.22;
        shadowX = blurredSpan(width, left, left + shape.width, sigma);
        shadowY = blurredSpan(height, top + down, top + down + shape.height, sigma);
    }
    // Past its shadow there is nothing of it.
    const double reach = std::max(shape.ears, shape.shadow > 0.0 ? shape.spread * 1.5 : 0.0) + 2.0;
    const auto from = static_cast<std::uint32_t>(std::clamp(left - reach, 0.0, static_cast<double>(width)));
    const auto to = static_cast<std::uint32_t>(std::clamp(right + reach, 0.0, static_cast<double>(width)));
    const double lowest = top + shape.height + reach;
    for (std::uint32_t y = 0; y < height; ++y)
    {
        const std::span row = out.subspan(std::size_t{y} * width, width);
        std::ranges::fill(row, 0U);
        if (y > lowest)
        {
            continue;
        }
        const float shade = shadowY.empty() ? 0.0F : shadowY[y] * static_cast<float>(shape.shadow * 255.0);
        const std::int64_t fromY = std::clamp<std::int64_t>(std::int64_t{y} - atY, 0, m_height - 1);
        for (std::uint32_t x = from; x < to; ++x)
        {
            const std::uint32_t under =
                shadowX.empty() ? 0 : static_cast<std::uint32_t>((shadowX[x] * shade) + 0.5F);
            const double away = distance(x + 0.5, y + 0.5);
            // Wider than what is drawn for a moment (it swings): its edge goes on.
            const std::int64_t fromX = std::clamp<std::int64_t>(std::int64_t{x} - atX, 0, m_width - 1);
            if (away >= 0.5 || shape.width <= 0.0 || shape.height <= 0.0)
            {
                row[x] = under << 24U;
                continue;
            }
            const std::uint32_t pixel =
                m_pixels[(static_cast<std::size_t>(fromY) * m_width) + static_cast<std::size_t>(fromX)];
            if (away <= -0.5)
            {
                row[x] = pixel;
                continue;
            }
            const auto cover = static_cast<std::uint32_t>(std::lround((0.5 - away) * 255.0));
            const auto part = [cover](std::uint32_t channel) { return ((channel * cover) + 127) / 255; };
            const std::uint32_t alpha = cover + ((under * (255 - cover)) + 127) / 255;
            row[x] = (alpha << 24U) | (part((pixel >> 16U) & 0xFFU) << 16U) |
                     (part((pixel >> 8U) & 0xFFU) << 8U) | part(pixel & 0xFFU);
        }
    }
}

} // namespace rmw::barapp
