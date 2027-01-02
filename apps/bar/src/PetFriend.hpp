#pragma once

#include "Pet.hpp"

#include "rmw/bar/Buddy.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace rmw::barapp
{

// The animal of the mouse a pet of the bar is, when it is one: "brasa", "dog"...
[[nodiscard]] std::optional<bar::buddy::Kind> friendOf(std::string_view pet) noexcept;
[[nodiscard]] providers::IconPixels drawFriend(bar::buddy::Kind kind, std::string_view coat, const PetLook& look,
                                               double scale);
[[nodiscard]] double friendRests(const PetLook& look) noexcept;
[[nodiscard]] providers::IconPixels friendPortrait(bar::buddy::Kind kind, std::string_view coat, int side);
[[nodiscard]] std::string friendName(bar::buddy::Kind kind, bool pt);

} // namespace rmw::barapp
