#pragma once

#include "rmw/domain/Rice.hpp"

#include <array>
#include <cstddef>
#include <vector>

// A bar being edited: where its widgets stand, and where one that is being dragged would go. Lengths along
// the bar, in logical pixels. The rules are the ones generateBarSource() writes into the bar (Source.cpp):
// the start zone from one end, the end zone to the other, the center one in the middle.
namespace rmw::bar
{

using ZoneLengths = std::array<std::vector<double>, 3>;

inline constexpr double kStripSpacing = 5.0;

struct StripLayout
{
    ZoneLengths at; // where each widget starts
    double length = 0.0;
};

// `inset`: from the bar's ends to its first and last widgets. `length` 0: as long as what it shows.
[[nodiscard]] StripLayout layoutStrip(const ZoneLengths& lengths, double length, double inset);
// As long as a bar must be to show them all (its length = "auto").
[[nodiscard]] double stripLength(const ZoneLengths& lengths, double inset);

struct StripPlace
{
    std::size_t zone = 0;
    std::size_t index = 0; // before the widget that is there now

    friend bool operator==(const StripPlace&, const StripPlace&) = default;
};

// Where a widget `dragged` long goes when its middle is at `pointer`: `lengths` are the others'. The place
// that would leave it nearest to the pointer.
[[nodiscard]] StripPlace dropPlace(const ZoneLengths& lengths, double length, double inset, double dragged,
                                   double pointer);

// The bar's margins once it is on another edge: as far from that edge as it was from its own, and the same at
// its ends.
[[nodiscard]] std::array<std::uint32_t, 4> marginsOn(const std::array<std::uint32_t, 4>& margin,
                                                     domain::BarPosition from,
                                                     domain::BarPosition to) noexcept;

} // namespace rmw::bar
