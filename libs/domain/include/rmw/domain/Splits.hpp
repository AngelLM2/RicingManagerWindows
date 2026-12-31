#pragma once

#include "rmw/base/Error.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::domain
{

// A screen cut into places for windows: a node is a place, or it is cut into parts, side by side or one above
// the other, each as large as its weight says against the others'. Every arrangement of the tiler is one, and
// so is the one a person draws ([tiling] own).
struct SplitNode
{
    static constexpr std::size_t kNobody = static_cast<std::size_t>(-1); // room that is left empty

    double weight = 1.0;
    bool sideBySide = true;       // how its parts are, when it has any
    std::vector<SplitNode> parts; // none: a place
    std::size_t place = 0;        // which one, from 0: the first window goes to the first

    [[nodiscard]] bool leaf() const noexcept { return parts.empty(); }

    friend bool operator==(const SplitNode&, const SplitNode&) = default;
};

inline constexpr std::size_t kMaxSplitPlaces = 16;

// "50 | 50(30 - 70)": two halves side by side, the second one cut in two, one above the other. `|` side by
// side, `-` one above the other; the numbers are shares of the room they are in. "100": all of it.
// The places are numbered in the order they are read.
[[nodiscard]] Result<SplitNode> splitsFromText(std::string_view text);
[[nodiscard]] std::string toString(const SplitNode& splits);
[[nodiscard]] std::size_t placesOf(const SplitNode& splits) noexcept;

} // namespace rmw::domain
