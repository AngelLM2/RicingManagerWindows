#pragma once

#include "rmw/domain/Color.hpp"
#include "rmw/providers/Windows.hpp"

#include <vector>

namespace rmw::barapp
{

// Water in a glass heart, or in a drop: what the water widget shows. Pixels only, as Prints.hpp.
class WaterVessel
{
public:
    enum class Kind : unsigned char
    {
        Heart,
        Drop,
    };

    WaterVessel() = default;
    WaterVessel(Kind kind, int side);

    [[nodiscard]] Kind kind() const noexcept { return m_kind; }
    [[nodiscard]] int side() const noexcept { return m_side; }

    // `part`: how full, 0..1. `phase` moves its surface along, and `swing` says how much of a swell there is
    // (0..1).
    [[nodiscard]] providers::IconPixels with(double part, double phase, double swing,
                                             const domain::Color& water, const domain::Color& glass) const;

private:
    Kind m_kind = Kind::Heart;
    int m_side = 0;
    std::vector<float> m_inside; // for each pixel, how far from the edge; less than 0: out of it
};

} // namespace rmw::barapp
