#include "rmw/domain/GraphicsCards.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace
{

using namespace rmw::domain;

const GraphicsCard kInside{"Intel(R) UHD Graphics 770", 0x8086, 0x4680, 0x7D251462, 0x100, false};
const GraphicsCard kLarge{"NVIDIA GeForce RTX 4070", 0x10DE, 0x2786, 0x51361462, 0x200, false};
const GraphicsCard kWindows{"Microsoft Basic Render Driver", 0x1414, 0x8C, 0, 0x300, true};

GraphicsCards laptop()
{
    return {{kLarge, kInside, kWindows}, {kInside, kLarge, kWindows}};
}

GraphicsSettings use(GraphicsUse how)
{
    GraphicsSettings settings;
    settings.use = how;
    return settings;
}

TEST(GraphicsCards, EachChoiceFindsItsCard)
{
    const auto cards = laptop();
    EXPECT_FALSE(chooseCard(cards, {}).card.has_value()) << "Windows decides";
    EXPECT_EQ(chooseCard(cards, use(GraphicsUse::Saving)).card->name, kInside.name);
    EXPECT_EQ(chooseCard(cards, use(GraphicsUse::Fastest)).card->name, kLarge.name);
    const auto named = chooseCard(cards, namedCard(cards.fastest, 1));
    EXPECT_EQ(named.card->luid, kInside.luid);
    EXPECT_FALSE(named.gone);
}

TEST(GraphicsCards, AreFoundAgainAfterWindowsStartsAgain)
{
    const auto settings = namedCard(laptop().fastest, 0);
    auto later = laptop();
    for (auto* const list : {&later.fastest, &later.saving})
    {
        for (GraphicsCard& card : *list)
        {
            card.luid += 0x5000;
        }
    }
    EXPECT_EQ(chooseCard(later, settings).card->luid, kLarge.luid + 0x5000);
}

TEST(GraphicsCards, OneThatWasTakenOutLeavesItToWindows)
{
    const auto settings = namedCard(laptop().fastest, 0);
    const auto chosen = chooseCard({{kInside, kWindows}, {kInside, kWindows}}, settings);
    EXPECT_FALSE(chosen.card.has_value());
    EXPECT_TRUE(chosen.gone);
    // The same model of another maker is another card.
    GraphicsCard other = kLarge;
    other.subsystem = 1;
    EXPECT_TRUE(chooseCard({{other}, {other}}, settings).gone);
}

TEST(GraphicsCards, TwoAlikeAreToldApart)
{
    GraphicsCard second = kLarge;
    second.luid = 0x250;
    const GraphicsCards two{{second, kLarge, kInside}, {kInside, kLarge, second}};
    const auto settings = namedCard(two.fastest, 0);
    EXPECT_EQ(settings.twin, 1);
    EXPECT_EQ(chooseCard(two, settings).card->luid, 0x250U);
    // One of them went: the other is as good.
    const auto chosen = chooseCard({{kLarge, kInside}, {kInside, kLarge}}, settings);
    EXPECT_EQ(chosen.card->luid, kLarge.luid);
    EXPECT_FALSE(chosen.gone);
}

TEST(GraphicsCards, WindowsOwnDrawingIsOfferedOnlyWhenItIsAllThereIs)
{
    EXPECT_EQ(usableCards(laptop().fastest).size(), 2U);
    const GraphicsCards bare{{kWindows}, {kWindows}};
    EXPECT_EQ(usableCards(bare.fastest).size(), 1U);
    EXPECT_EQ(chooseCard(bare, use(GraphicsUse::Fastest)).card->name, kWindows.name);
    EXPECT_FALSE(chooseCard({}, use(GraphicsUse::Saving)).card.has_value());
    EXPECT_EQ(namedCard({}, 3), GraphicsSettings{});
}

} // namespace
