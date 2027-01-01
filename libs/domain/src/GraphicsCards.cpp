#include "rmw/domain/GraphicsCards.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>

namespace rmw::domain
{
namespace
{

constexpr auto kUses = std::to_array<std::pair<GraphicsUse, std::string_view>>({
    {GraphicsUse::Auto, "auto"},
    {GraphicsUse::Saving, "saving"},
    {GraphicsUse::Fastest, "fastest"},
    {GraphicsUse::Card, "card"},
});

// The same model from the same maker. The name too: some drivers leave the subsystem at zero.
bool alike(const GraphicsCard& a, const GraphicsCard& b)
{
    return a.vendor == b.vendor && a.device == b.device && a.subsystem == b.subsystem && a.name == b.name;
}

// Cards alike in the order of their LUIDs: the two orders of Windows may put them in either.
std::vector<GraphicsCard> twins(std::span<const GraphicsCard> cards, const GraphicsCard& of)
{
    std::vector<GraphicsCard> found;
    std::ranges::copy_if(cards, std::back_inserter(found),
                         [&](const GraphicsCard& card) { return alike(card, of); });
    std::ranges::sort(found, {}, &GraphicsCard::luid);
    return found;
}

} // namespace

std::string_view toString(GraphicsUse use) noexcept
{
    const auto found = std::ranges::find(kUses, use, &std::pair<GraphicsUse, std::string_view>::first);
    return found == kUses.end() ? kUses.front().second : found->second;
}

std::optional<GraphicsUse> graphicsUseFromName(std::string_view name) noexcept
{
    const auto found = std::ranges::find(kUses, name, &std::pair<GraphicsUse, std::string_view>::second);
    return found == kUses.end() ? std::nullopt : std::optional(found->first);
}

std::vector<GraphicsCard> usableCards(std::span<const GraphicsCard> cards)
{
    std::vector<GraphicsCard> real;
    std::ranges::copy_if(cards, std::back_inserter(real),
                         [](const GraphicsCard& card) { return !card.software; });
    return real.empty() ? std::vector(cards.begin(), cards.end()) : real;
}

GraphicsSettings namedCard(std::span<const GraphicsCard> cards, std::size_t index)
{
    if (index >= cards.size())
    {
        return {};
    }
    const GraphicsCard& card = cards[index];
    const auto same = twins(cards, card);
    const auto which = std::ranges::find(same, card.luid, &GraphicsCard::luid) - same.begin();
    return {GraphicsUse::Card, card.name,      card.vendor,
            card.device,       card.subsystem, static_cast<int>(which)};
}

ChosenCard chooseCard(const GraphicsCards& cards, const GraphicsSettings& settings)
{
    const auto first = [](const std::vector<GraphicsCard>& from) -> ChosenCard {
        const auto usable = usableCards(from);
        return {usable.empty() ? std::nullopt : std::optional(usable.front()), false};
    };
    switch (settings.use)
    {
    case GraphicsUse::Auto:
        return {};
    case GraphicsUse::Saving:
        return first(cards.saving);
    case GraphicsUse::Fastest:
        return first(cards.fastest);
    case GraphicsUse::Card:
        break;
    }
    const auto usable = usableCards(cards.fastest);
    const auto same = twins(
        usable, {settings.name, settings.vendor, settings.device, settings.subsystem, 0, false});
    if (same.empty())
    {
        return {std::nullopt, true};
    }
    // One of two alike was taken out: the one that is left is as good.
    const auto which = std::min(static_cast<std::size_t>(std::max(settings.twin, 0)), same.size() - 1);
    return {same[which], false};
}

} // namespace rmw::domain
