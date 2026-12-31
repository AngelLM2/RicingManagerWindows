#include "rmw/bar/Strip.hpp"

#include "rmw/bar/Geometry.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace rmw::bar
{
namespace
{

constexpr double kApart = 8.0; // between two zones of a bar as long as its content

double sum(const std::vector<double>& lengths) noexcept
{
    return lengths.empty() ? 0.0
                           : std::accumulate(lengths.begin(), lengths.end(), 0.0) +
                                 (kStripSpacing * static_cast<double>(lengths.size() - 1));
}

std::size_t sideOf(domain::BarPosition position) noexcept
{
    switch (position) // margins: top, right, bottom, left
    {
    case domain::BarPosition::Top:
        return 0;
    case domain::BarPosition::Right:
        return 1;
    case domain::BarPosition::Bottom:
        return 2;
    case domain::BarPosition::Left:
        break;
    }
    return 3;
}

} // namespace

double stripLength(const ZoneLengths& lengths, double inset)
{
    const double start = lengths[0].empty() ? 0.0 : sum(lengths[0]) + inset;
    const double end = lengths[2].empty() ? 0.0 : sum(lengths[2]) + inset;
    if (lengths[1].empty())
    {
        return start + end + kApart;
    }
    return sum(lengths[1]) + (2.0 * std::max({start > 0.0 ? start + kApart : 0.0, end > 0.0 ? end + kApart : 0.0, inset}));
}

StripLayout layoutStrip(const ZoneLengths& lengths, double length, double inset)
{
    StripLayout layout;
    layout.length = length > 0.0 ? length : stripLength(lengths, inset);
    const std::array<double, 3> starts = {inset, (layout.length - sum(lengths[1])) / 2.0,
                                          layout.length - inset - sum(lengths[2])};
    for (std::size_t zone = 0; zone < lengths.size(); ++zone)
    {
        double at = starts[zone];
        for (const double item : lengths[zone])
        {
            layout.at[zone].push_back(at);
            at += item + kStripSpacing;
        }
    }
    return layout;
}

StripPlace dropPlace(const ZoneLengths& lengths, double length, double inset, double dragged, double pointer)
{
    StripPlace best;
    double nearest = -1.0;
    for (std::size_t zone = 0; zone < lengths.size(); ++zone)
    {
        for (std::size_t index = 0; index <= lengths[zone].size(); ++index)
        {
            ZoneLengths with = lengths;
            with[zone].insert(with[zone].begin() + static_cast<std::ptrdiff_t>(index), dragged);
            const StripLayout layout = layoutStrip(with, length, inset);
            const double away = std::abs(layout.at[zone][index] + (dragged / 2.0) - pointer);
            if (nearest < 0.0 || away < nearest - 0.01)
            {
                nearest = away;
                best = {zone, index};
            }
        }
    }
    return best;
}

std::array<std::uint32_t, 4> marginsOn(const std::array<std::uint32_t, 4>& margin, domain::BarPosition from,
                                       domain::BarPosition to) noexcept
{
    if (from == to)
    {
        return margin;
    }
    const std::size_t side = sideOf(from);
    const std::uint32_t away = margin[side];                                       // from the screen's edge
    const std::uint32_t inner = margin[(side + 2) % 4];                            // on its inner side
    const std::uint32_t ends = std::max(margin[(side + 1) % 4], margin[(side + 3) % 4]);
    const std::size_t next = sideOf(to);
    std::array<std::uint32_t, 4> out{};
    out[next] = away;
    out[(next + 2) % 4] = inner;
    out[(next + 1) % 4] = ends;
    out[(next + 3) % 4] = ends;
    return out;
}

} // namespace rmw::bar
