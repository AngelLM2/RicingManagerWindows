#pragma once

#include "Pet.hpp"

#include <string_view>

// The detailed cat: small pixels, and a body of its own under them. Each part of it (the head, a leg, a piece
// of the tail) is a round shape in a pose; the pixels get the light, the stripes and the lines from the shape
// they fall on, so every step, breath and stretch is drawn, not only the few of a drawing made by hand.
namespace rmw::barapp
{

// Its feet are on the lower edge, in the middle. Its pixels are the screen's; from 200% on, two by two.
[[nodiscard]] providers::IconPixels drawFineCat(std::string_view coat, const PetLook& look, double scale);

// How long a picture of it lasts while it rests, seconds: shorter while it washes or its tail is restless.
[[nodiscard]] double fineCatRests(const PetLook& look) noexcept;

// How large the picture is, logical pixels.
inline constexpr double kFineCatWidth = 62.0;
inline constexpr double kFineCatHeight = 39.0;
inline constexpr double kFineCatAbove = 20.0; // for hearts and dreams

} // namespace rmw::barapp
