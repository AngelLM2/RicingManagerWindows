#pragma once

#include "rmw/domain/Color.hpp"
#include "rmw/domain/Rice.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

// Pointers drawn by us, in any colors: [cursors] style in a rice. Pure arithmetic: the same bytes on any PC.
namespace rmw::domain
{

struct CursorColors
{
    Color fill{255, 255, 255, 255};
    Color outline{0, 0, 0, 255};
    Color accent{45, 125, 255, 255};

    friend bool operator==(const CursorColors&, const CursorColors&) = default;
};

// Every style, in the order they are offered.
[[nodiscard]] std::span<const CursorStyle> cursorStyles() noexcept;

// The colors a rice's drawn pointers have: its own, by their names in the palette, and for the ones it leaves
// out the accent, a line that is seen around it, and another shade of it.
[[nodiscard]] CursorColors cursorColorsOf(const Rice& rice);

// The pointer for `role`, as a file Windows reads: a .cur with the sizes it asks for, or, for the two that
// wait (working and busy), an .ani whose ring turns.
[[nodiscard]] std::vector<std::byte> drawCursorFile(CursorStyle style, const CursorColors& colors,
                                                    CursorRole role);
// "ani" or "cur".
[[nodiscard]] std::string_view cursorFileType(CursorRole role) noexcept;

// A picture of it `side` x `side` pixels, straight RGBA, for whoever offers it.
[[nodiscard]] std::vector<std::uint8_t> drawCursorPicture(CursorStyle style, const CursorColors& colors,
                                                          CursorRole role, int side);

} // namespace rmw::domain
