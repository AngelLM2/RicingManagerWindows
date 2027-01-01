#pragma once

#include "rmw/bar/BuddyMind.hpp"

#include <vector>

// The companion's sounds: soft paws for each click, and a voice for each animal. Made by us with arithmetic,
// as the rest of it: no recording of anyone's.
namespace rmw::bar::buddy
{

inline constexpr int kSoundRate = 44'100;

// One channel, -1..1, at kSoundRate.
[[nodiscard]] std::vector<float> soundOf(Kind kind, Sound sound);

} // namespace rmw::bar::buddy
