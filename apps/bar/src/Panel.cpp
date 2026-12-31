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

void PanelFrame::resize(std::uint32_t width, std::uint32_t height, std::uint32_t factor, const PanelShape& shape)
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
                std::size_t at = (((std::size_t{y} * m_factor) + dy) * rowOfDrawn) + (std::size_t{x} * m_factor);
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

} // namespace rmw::barapp
