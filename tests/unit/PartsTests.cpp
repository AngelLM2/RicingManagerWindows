// The parts of a look, one by one on and off.

#include "rmw/bar/Plan.hpp"
#include "rmw/domain/CursorArt.hpp"
#include "rmw/domain/Parts.hpp"
#include "rmw/domain/RiceParser.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace
{

using namespace rmw::domain;

constexpr std::string_view kWhole = R"(schema = 1
[meta]
name = "Whole"
[palette]
accent = "#ff4fa3"
[appearance]
mode = "dark"
accent = "#2cd5c4"
[wallpaper]
background = "#101020"
[cursors]
style = "neon"
[sounds]
scheme = "none"
[windows]
corners = "round"
[[bar]]
hide_native_taskbar = true
left = ["start"]
right = ["clock"]
[[widget]]
kind = "clock"
[pet]
[island]
)";

Rice whole()
{
    Diagnostics diagnostics;
    auto rice = parseRice(kWhole, diagnostics);
    EXPECT_TRUE(rice.has_value());
    return rice.value_or(Rice{});
}

TEST(LookParts, EachIsThereAndLeavesAlone)
{
    const Rice rice = whole();
    for (const LookPart& part : lookParts())
    {
        EXPECT_EQ(findLookPart(part.id), &part);
        if (part.id == "character")
        {
            continue; // no part of a look: it is on the bar and in the island
        }
        const bool there = part.id != "icons" && part.id != "lockscreen";
        EXPECT_EQ(hasPart(rice, part.id), there) << part.id;
        const Rice without = withoutParts(rice, std::vector<std::string>{std::string(part.id)});
        const Rice alone = onlyPart(rice, part.id);
        for (const LookPart& other : lookParts())
        {
            if (other.id == "character")
            {
                continue;
            }
            const bool had = hasPart(rice, other.id);
            EXPECT_EQ(hasPart(without, other.id), had && other.id != part.id) << part.id << " " << other.id;
            EXPECT_EQ(hasPart(alone, other.id), had && other.id == part.id) << part.id << " " << other.id;
        }
        EXPECT_EQ(alone.meta.name, "Whole");
    }
    EXPECT_EQ(findLookPart("toaster"), nullptr);
}

TEST(LookParts, TheCharacterIsWhereverItHasAPlace)
{
    const Rice rice = whole();
    EXPECT_TRUE(hasPart(rice, "character"));
    EXPECT_TRUE(hasPart(onlyPart(rice, "bar"), "character"));
    EXPECT_TRUE(hasPart(onlyPart(rice, "island"), "character"));
    EXPECT_FALSE(hasPart(onlyPart(rice, "pet"), "character"));
    const auto parts = rmw::bar::planParts();
    EXPECT_NE(std::ranges::find(parts, "character"), parts.end()) << "the bar hears of it";
}

TEST(LookParts, ThePointersKeepTheColorsTheAccentLentThem)
{
    const Rice rice = whole();
    const CursorColors colors = cursorColorsOf(rice);
    EXPECT_EQ(cursorColorsOf(withoutParts(rice, std::vector<std::string>{"appearance"})), colors);
    EXPECT_EQ(cursorColorsOf(onlyPart(rice, "cursors")), colors);
}

TEST(LookParts, ThePlanKeepsWhatIsOffAndDoesNotShowIt)
{
    auto plan = rmw::bar::planFromRice(whole());
    ASSERT_TRUE(plan.has_value());
    EXPECT_TRUE(rmw::bar::hidesNativeTaskbar(*plan));
    plan->off = {"bar", "pet"};
    const auto back = rmw::bar::planFromJson(rmw::bar::toJson(*plan));
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->off, plan->off);
    EXPECT_EQ(back->bars.size(), 1u) << "it is all there, for when it is on again";
    EXPECT_TRUE(back->pet.has_value());
    EXPECT_FALSE(rmw::bar::hidesNativeTaskbar(*back)) << "Windows' taskbar has its place back";
    EXPECT_FALSE(rmw::bar::isEmpty(*back)) << "the widgets and the island show";
    plan->off = {"bar", "widgets", "pet", "island"};
    EXPECT_TRUE(rmw::bar::isEmpty(*plan));
    // Another look leaves the switches as they are.
    EXPECT_EQ(rmw::bar::after(*plan, *rmw::bar::planFromRice(whole()), "C:/rices/b").off, plan->off);
}

} // namespace
