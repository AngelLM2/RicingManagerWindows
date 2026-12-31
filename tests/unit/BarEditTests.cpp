#include "rmw/bar/Echo.hpp"
#include "rmw/bar/Edit.hpp"
#include "rmw/bar/Geometry.hpp"
#include "rmw/bar/Plan.hpp"
#include "rmw/bar/Strip.hpp"
#include "rmw/domain/RiceParser.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

// A bar changed on the screen: where what is dragged goes, and what of it is written into the rice.
namespace
{

using namespace rmw::bar;
using namespace rmw::domain;

TEST(BarStrip, StandsAsTheBarDoes)
{
    const ZoneLengths lengths = {{{40.0, 100.0}, {60.0}, {50.0, 30.0}}};
    const StripLayout layout = layoutStrip(lengths, 1000.0, 8.0);
    EXPECT_DOUBLE_EQ(layout.at[0][0], 8.0);
    EXPECT_DOUBLE_EQ(layout.at[0][1], 8.0 + 40.0 + kStripSpacing);
    EXPECT_DOUBLE_EQ(layout.at[1][0], 470.0) << "in the middle";
    EXPECT_DOUBLE_EQ(layout.at[2][1], 1000.0 - 8.0 - 30.0) << "to the end";
    EXPECT_DOUBLE_EQ(layout.length, 1000.0);
    EXPECT_GE(stripLength(lengths, 8.0), 40.0 + 100.0 + 60.0 + 50.0 + 30.0) << "room for all of them";
}

TEST(BarStrip, WhatIsDraggedGoesWhereItIsLetGoOf)
{
    const ZoneLengths lengths = {{{40.0, 40.0}, {60.0}, {50.0, 30.0}}};
    EXPECT_EQ(dropPlace(lengths, 1000.0, 8.0, 40.0, 10.0), (StripPlace{0, 0}));
    EXPECT_EQ(dropPlace(lengths, 1000.0, 8.0, 40.0, 120.0), (StripPlace{0, 2}));
    EXPECT_EQ(dropPlace(lengths, 1000.0, 8.0, 40.0, 990.0), (StripPlace{2, 2}));
    EXPECT_EQ(dropPlace(lengths, 1000.0, 8.0, 40.0, 560.0).zone, 1u);
    EXPECT_EQ(dropPlace({}, 1000.0, 8.0, 40.0, 500.0).zone, 1u) << "an empty bar: its middle";
}

TEST(BarStrip, ItsMarginsGoAlongToAnotherEdge)
{
    // A dock 10 above the bottom, taken to the top and to the left.
    const std::array<std::uint32_t, 4> dock = {0, 0, 10, 0};
    EXPECT_EQ(marginsOn(dock, BarPosition::Bottom, BarPosition::Top),
              (std::array<std::uint32_t, 4>{10, 0, 0, 0}));
    EXPECT_EQ(marginsOn(dock, BarPosition::Bottom, BarPosition::Left),
              (std::array<std::uint32_t, 4>{0, 0, 0, 10}));
    EXPECT_EQ(marginsOn(dock, BarPosition::Bottom, BarPosition::Bottom), dock);
}

// A bar as a rice's file has it, and as it shows.
struct Both
{
    BarConfig raw;
    BarConfig shown;
    std::vector<PaletteEntry> palette;
};

Both barOf(std::string_view text)
{
    Diagnostics diagnostics;
    const auto rice =
        parseRice("schema = 1\n[meta]\nname = \"x\"\n[palette]\nnight = \"#101020\"\nteal = \"#2CD5C4\"\n" +
                      std::string(text),
                  diagnostics);
    EXPECT_TRUE(rice.has_value());
    const auto plan = planFromRice(*rice);
    EXPECT_TRUE(plan.has_value());
    return {rice->bars.front(), plan->bars.front(), rice->palette};
}

bool writes(const BarConfig& bar, std::string_view key)
{
    return std::ranges::find(bar.keys, key) != bar.keys.end();
}

TEST(BarEdit, WritesWhatChangedAndNothingElse)
{
    auto [raw, shown, palette] = barOf("[[bar]]\nstyle = \"dock\"\nbackground = { kind = \"acrylic\", tint = "
                                       "\"palette.night\", opacity = 0.8 }\n");
    BarConfig now = shown;
    now.thickness = 70;
    now.background.opacity = 0.5;
    writeChange(raw, shown, now, std::vector<std::string>{"thickness", "background"}, palette);
    EXPECT_EQ(raw.thickness, 70u);
    EXPECT_TRUE(writes(raw, "thickness"));
    EXPECT_FALSE(writes(raw, "radius")) << "still the style's";
    ASSERT_TRUE(raw.background.tint.has_value());
    EXPECT_TRUE(raw.background.tint->isPalette()) << "its color keeps its name";
    EXPECT_EQ(raw.background.opacity, 0.5);

    // A color of the palette is written by its name, any other as it is; "automatic" is no color.
    BarConfig painted = now;
    painted.background.tint = ColorRef{palette[1].color};
    painted.foreground = ColorRef{Color{1, 2, 3, 255}};
    writeChange(raw, now, painted, std::vector<std::string>{"background", "foreground"}, palette);
    EXPECT_EQ(raw.background.tint->toString(), "palette.teal");
    EXPECT_EQ(raw.foreground->toString(), "#010203");
    BarConfig plain = painted;
    plain.background.tint.reset();
    plain.foreground.reset();
    writeChange(raw, painted, plain, std::vector<std::string>{"background", "foreground"}, palette);
    EXPECT_FALSE(raw.background.tint.has_value());
    EXPECT_FALSE(writes(raw, "foreground"));
}

TEST(BarEdit, AnotherStyleKeepsTheColorsAndTheApps)
{
    auto [raw, shown, palette] =
        barOf("[[bar]]\nmonitor = \"left\"\nstyle = \"dock\"\nbackground = { kind = \"acrylic\", tint = "
              "\"palette.night\" }\n"
              "center = [\"start\", { id = \"dock\", pinned = [\"notepad.exe\"] }]\n");
    writeStyle(raw, shown, BarStyle::Status, palette);
    EXPECT_EQ(raw.style, BarStyle::Status);
    EXPECT_EQ(raw.background.tint->toString(), "palette.night");
    EXPECT_FALSE(writes(raw, "thickness"));
    EXPECT_EQ(raw.monitor.toString(), "left");
    const BarConfig thin = inStyle(shown, BarStyle::Status);
    EXPECT_EQ(thin.position, BarPosition::Top);
    // The thin one has no dock: the pinned apps wait in its windows, and are there again in the next dock.
    const BarConfig back = inStyle(thin, BarStyle::Dock);
    const auto dock = std::ranges::find(back.center, "dock", &BarItem::id);
    ASSERT_NE(dock, back.center.end());
    const auto* pinned = dock->config.find("pinned");
    ASSERT_NE(pinned, nullptr);
    EXPECT_EQ(std::get<Value::Array>(pinned->data).size(), 1u);
    EXPECT_EQ(dock->config.find("icons"), nullptr) << "how a thin bar draws them does not come along";
}

std::vector<std::string> appsIn(const BarItem& dock)
{
    std::vector<std::string> out;
    if (const auto* pinned = dock.config.find("pinned"))
    {
        for (const Value& app : std::get<Value::Array>(pinned->data))
        {
            out.push_back(std::get<std::string>(app.data));
        }
    }
    return out;
}

TEST(BarTiles, TheAppsOfADockGoAnywhereOnTheBar)
{
    auto [raw, shown, palette] = barOf("[[bar]]\nposition = \"bottom\"\nleft = [\"start\"]\n"
                                       "center = [{ id = \"dock\", icons = \"line\", pinned = [\"a\", \"b\", "
                                       "\"c\"] }]\nright = [\"clock\"]\n");
    Tiles tiles = tilesOf(shown);
    ASSERT_EQ(tiles[1].size(), 4u) << "three apps, and the other open ones";
    EXPECT_TRUE(tiles[1][3].rest);
    BarConfig same = shown;
    gather(same, tiles);
    ASSERT_EQ(same.center.size(), 1u);
    EXPECT_EQ(same.center[0].config, shown.center[0].config) << "nothing moved: nothing changes";

    // Another order; then one of them beside the clock.
    std::swap(tiles[1][0], tiles[1][2]);
    tiles[2].push_back(tiles[1][1]);
    tiles[1].erase(tiles[1].begin() + 1);
    BarConfig now = shown;
    gather(now, tiles);
    EXPECT_EQ(appsIn(now.center[0]), (std::vector<std::string>{"c", "a"}));
    EXPECT_TRUE(showsOthers(now.center[0]));
    ASSERT_EQ(now.right.size(), 2u);
    EXPECT_EQ(appsIn(now.right[1]), std::vector<std::string>{"b"});
    EXPECT_FALSE(showsOthers(now.right[1]));
    EXPECT_NE(now.right[1].config.find("icons"), nullptr) << "drawn as the others are";

    // A widget between two apps parts the dock; back beside them it is one again.
    Tiles parted = tilesOf(now);
    ASSERT_EQ(parted[2].size(), 2u) << "the one that shows only its app has no \"other apps\"";
    parted[1].insert(parted[1].begin() + 1, parted[2][0]);
    gather(now, parted);
    ASSERT_EQ(now.center.size(), 3u);
    EXPECT_FALSE(showsOthers(now.center[0]));
    EXPECT_TRUE(showsOthers(now.center[2]));

    // Another shape of the bar has one dock, with all of them.
    const BarConfig dock = inStyle(now, BarStyle::Dock);
    const auto all = std::ranges::find(dock.center, "dock", &BarItem::id);
    ASSERT_NE(all, dock.center.end());
    EXPECT_EQ(appsIn(*all).size(), 3u);
    EXPECT_TRUE(showsOthers(*all));
}

TEST(BarStretch, FromItsEndsAndAlongItsEdge)
{
    // A bar of 800 in the middle of 1900 (10 of margin at each end): both its ends go.
    const Span was{560.0, 1360.0};
    const auto pull = [&](Grip grip, double by) {
        return stretched(grip, was, 10.0, 1910.0, 1920.0, by, 640.0, 160.0, 1.0);
    };
    Stretch now = pull(Grip::End, 100.0);
    EXPECT_NEAR(now.length.value * 19.2, 1000.0, 1.0);
    EXPECT_DOUBLE_EQ(now.place, 50.0);
    EXPECT_NEAR(pull(Grip::Start, 100.0).length.value * 19.2, 600.0, 1.0);
    // Near what it shows it holds on to that; near the whole edge, to all of it.
    EXPECT_TRUE(pull(Grip::End, -77.0).length.fit);
    EXPECT_DOUBLE_EQ(pull(Grip::End, 547.0).length.value, 100.0);
    // Carried: to a side, and it holds on to the middle and the ends.
    now = pull(Grip::Whole, -300.0);
    EXPECT_NEAR(now.length.value * 19.2, 800.0, 1.0);
    EXPECT_NEAR(now.place, 22.7, 0.1);
    EXPECT_DOUBLE_EQ(pull(Grip::Whole, 6.0).place, 50.0);
    EXPECT_DOUBLE_EQ(pull(Grip::Whole, -5000.0).place, 0.0);
    EXPECT_DOUBLE_EQ(pull(Grip::Whole, 545.0).place, 100.0);
    // Out of the middle, only the end in the hand goes.
    const Span aside{10.0, 610.0};
    now = stretched(Grip::End, aside, 10.0, 1910.0, 1920.0, 200.0, 300.0, 160.0, 1.0);
    EXPECT_NEAR(now.length.value * 19.2, 800.0, 1.0);
    EXPECT_DOUBLE_EQ(now.place, 0.0);
    EXPECT_GE(stretched(Grip::End, aside, 10.0, 1910.0, 1920.0, -5000.0, 300.0, 160.0, 1.0).length.value *
                  19.2,
              159.0);
}

TEST(BarStretch, WhatWasPulledIsWhereTheBarGoes)
{
    BarConfig bar;
    bar.thickness = 48;
    bar.margin = {0, 10, 8, 10};
    const Rect screen{0, 0, 1920, 1080};
    const Rect before = windowRect(bar, screen, 1.0);
    EXPECT_EQ(before, (Rect{10, 1024, 1910, 1072}));
    for (const double by : {-850.0, -731.0, -400.0, -33.0})
    {
        const Stretch now = stretched(Grip::End, {10.0, 1910.0}, 10.0, 1910.0, 1920.0, by, 300.0, 160.0, 1.0);
        bar.length = now.length;
        bar.place = now.place;
        const Rect at = windowRect(bar, screen, 1.0);
        EXPECT_NEAR(at.width(), 1900.0 + (2.0 * by), 2.0);
        EXPECT_NEAR(at.left - 10, 1910 - at.right, 2.0);
    }
    // To the file and back.
    auto [raw, shown, palette] = barOf("[[bar]]\nposition = \"bottom\"\nlength = \"42.5%\"\nplace = 22.5\n");
    EXPECT_DOUBLE_EQ(raw.place, 22.5);
    BarConfig moved = shown;
    moved.place = 80.0;
    writeChange(raw, shown, moved, std::vector<std::string>{"place"}, palette);
    EXPECT_DOUBLE_EQ(raw.place, 80.0);
}

TEST(BarEchoes, APlanFromBeforeTheLastChangeIsPassedOver)
{
    using namespace std::chrono_literals;
    const Echoes::TimePoint start{};
    Echoes echoes;
    EXPECT_FALSE(echoes.isOld("0", start)) << "nothing was changed here";
    // Moved, written; moved again, on its way. The plan of the first one comes.
    echoes.asked(start);
    echoes.written("0", "1", start + 50ms);
    echoes.asked(start + 900ms);
    EXPECT_TRUE(echoes.isOld("1", start + 1000ms));
    echoes.written("1", "2", start + 1050ms);
    EXPECT_TRUE(echoes.isOld("1", start + 1500ms)) << "read late: it tells of the first move";
    EXPECT_TRUE(echoes.isOld("0", start + 1500ms)) << "or for another reason, of none";
    EXPECT_FALSE(echoes.isOld("2", start + 1900ms)) << "here it is";
    // From there on, what the file says is what there is: undone, put back by hand.
    EXPECT_FALSE(echoes.isOld("1", start + 2000ms));
    EXPECT_FALSE(echoes.until().has_value());
}

TEST(BarEchoes, NothingIsWaitedForTooLong)
{
    using namespace std::chrono_literals;
    const Echoes::TimePoint start{};
    Echoes echoes;
    echoes.asked(start);
    echoes.written("0", "1", start);
    EXPECT_TRUE(echoes.isOld("0", start + 1s));
    EXPECT_EQ(echoes.until(), std::optional(start + Echoes::kPatience));
    EXPECT_FALSE(echoes.isOld("0", start + Echoes::kPatience + 1ms)) << "the core never took it";
    // Changed elsewhere after us: that is newer.
    echoes.asked(start);
    echoes.written("0", "1", start);
    EXPECT_FALSE(echoes.isOld("theirs", start + 1s));
    // There and back again: a plan of then says the same as the file does now.
    echoes.asked(start);
    echoes.written("0", "1", start);
    echoes.asked(start);
    echoes.written("1", "0", start);
    EXPECT_FALSE(echoes.isOld("0", start + 1s));
    // Not written, and a plan that does not say what it was made from.
    echoes.asked(start);
    EXPECT_FALSE(echoes.isOld("", start));
    echoes.written("0", "0", start);
    EXPECT_FALSE(echoes.isOld("0", start));
    EXPECT_NE(stampOf("[bar]"), stampOf("[bar] "));
}

} // namespace
