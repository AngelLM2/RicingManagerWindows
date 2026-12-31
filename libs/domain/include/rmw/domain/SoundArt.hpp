#pragma once

#include "rmw/domain/Rice.hpp"

#include <cstddef>
#include <span>
#include <vector>

// Sounds made by us, for every event of Windows: [sounds] pack in a rice. Pure arithmetic: the same bytes on
// any PC, and no recording of anyone's.
namespace rmw::domain
{

// Every pack, in the order they are offered.
[[nodiscard]] std::span<const SoundPack> soundPacks() noexcept;

// The sound of `event`, as a .wav Windows plays: 16-bit PCM, one channel, at 44.1 kHz.
[[nodiscard]] std::vector<std::byte> soundArt(SoundPack pack, SoundEvent event);

// Three of a pack's sounds, one after the other, for whoever offers it.
[[nodiscard]] std::vector<std::byte> soundPackSample(SoundPack pack);

} // namespace rmw::domain
