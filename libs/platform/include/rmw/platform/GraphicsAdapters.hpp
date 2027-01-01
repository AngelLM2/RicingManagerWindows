#pragma once

#include "rmw/base/Error.hpp"
#include "rmw/domain/GraphicsCards.hpp"

#include <cstdint>
#include <memory>

struct IDXGIAdapter1;

namespace rmw::platform
{

// The graphics cards of this PC now. It may wake a card that sleeps: when somebody asks, not every second.
// RMW_TEST_CARDS="A card|Another" in the environment adds made-up ones, which cannot be drawn on (for the
// tests of a PC that has none).
[[nodiscard]] Result<domain::GraphicsCards> graphicsCards();

struct ReleaseAdapter
{
    void operator()(IDXGIAdapter1* adapter) const noexcept;
};
using GraphicsAdapter = std::unique_ptr<IDXGIAdapter1, ReleaseAdapter>;
// The card itself, for Direct3D. NotFound: it is not there anymore.
[[nodiscard]] Result<GraphicsAdapter> openGraphicsCard(std::uint64_t luid);

} // namespace rmw::platform
