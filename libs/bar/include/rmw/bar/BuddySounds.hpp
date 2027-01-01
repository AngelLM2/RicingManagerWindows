#pragma once

#include "rmw/bar/BuddyMind.hpp"

#include <vector>

// The companion's sounds: soft paws for each click, and a voice for each animal. Made by us with arithmetic,
// as the rest of it: no recording of anyone's.
namespace rmw::bar::buddy
{

inline constexpr int kSoundRate = 44'100;

// One channel, -1..1, at kSoundRate.
// `take`: which of kTakes, for the clicks; the rest is the same in all.
[[nodiscard]] std::vector<float> soundOf(Kind kind, Sound sound, int take = 0);

} // namespace rmw::bar::buddy
