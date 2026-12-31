#include "rmw/bar/Edit.hpp"
#include "rmw/bar/Plan.hpp"
#include "rmw/bar/Strip.hpp"
#include "rmw/domain/RiceParser.hpp"

#include <gtest/gtest.h>

#include <algorithm>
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

} // namespace
