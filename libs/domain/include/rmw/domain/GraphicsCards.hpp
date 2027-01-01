#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The graphics cards of a PC and which one draws the live wallpapers ([graphics] of settings.toml), without
// Windows: the lists come from rmw::platform::graphicsCards(), or are made up by the tests.
namespace rmw::domain
{

// A card as Windows describes it. `luid` changes at every start of Windows: never kept.
struct GraphicsCard
{
    std::string name;
    std::uint32_t vendor = 0;
    std::uint32_t device = 0;
    std::uint32_t subsystem = 0;
    std::uint64_t luid = 0;
    bool software = false; // Windows' own drawing, without a card

    friend bool operator==(const GraphicsCard&, const GraphicsCard&) = default;
};

// Every card, in the two orders Windows gives.
struct GraphicsCards
{
    std::vector<GraphicsCard> fastest; // the fastest first
    std::vector<GraphicsCard> saving;  // the one that spends the least first
};

enum class GraphicsUse : std::uint8_t
{
    Auto,    // Windows decides
    Saving,  // the one that saves energy
    Fastest, // the fastest
    Card,    // the one named
};

struct GraphicsSettings
{
    GraphicsUse use = GraphicsUse::Auto;
    // Card: what it is known by from one start to the next.
    std::string name;
    std::uint32_t vendor = 0;
    std::uint32_t device = 0;
    std::uint32_t subsystem = 0;
    int twin = 0; // which one of several alike (0: the first)

    friend bool operator==(const GraphicsSettings&, const GraphicsSettings&) = default;
};

[[nodiscard]] std::string_view toString(GraphicsUse use) noexcept;
[[nodiscard]] std::optional<GraphicsUse> graphicsUseFromName(std::string_view name) noexcept;

// The cards a person chooses from: the real ones, or Windows' own drawing when it is all there is.
[[nodiscard]] std::vector<GraphicsCard> usableCards(std::span<const GraphicsCard> cards);

// The settings that name `cards[index]`.
[[nodiscard]] GraphicsSettings namedCard(std::span<const GraphicsCard> cards, std::size_t index);

struct ChosenCard
{
    std::optional<GraphicsCard> card; // none: Windows decides
    bool gone = false;                // the named card is not in this PC now
};
[[nodiscard]] ChosenCard chooseCard(const GraphicsCards& cards, const GraphicsSettings& settings);

} // namespace rmw::domain
