#include "rmw/settings/PluginShelf.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace
{

using namespace rmw;

constexpr std::string_view kWeather = "io.github.angellm2.weather";

domain::Rice twoBars()
{
    domain::Rice rice;
    rice.bars.resize(2);
    rice.bars[0].right = {{"tray", {}}, {"clock", {}}};
    rice.bars[1].left = {{"dock", {}}};
    return rice;
}

// Up to 3.3 it always went to the first bar.
TEST(PluginShelf, AWidgetGoesToTheBarThatWasChosen)
{
    domain::Rice rice = twoBars();
    EXPECT_TRUE(settings::putOnBar(rice, kWeather, 1));
    EXPECT_EQ(settings::barsWith(rice, kWeather), std::vector<std::size_t>{1});
    EXPECT_TRUE(settings::putOnBar(rice, kWeather, 0));
    EXPECT_TRUE(settings::putOnBar(rice, kWeather, 0)); // there already: once
    ASSERT_EQ(rice.bars[0].right.size(), 3u);
    EXPECT_EQ(rice.bars[0].right[1].id, kWeather); // before the clock
    ASSERT_EQ(rice.pluginRequirements.size(), 1u);

    settings::takeOffBar(rice, kWeather, 0);
    EXPECT_EQ(rice.pluginRequirements.size(), 1u); // the other bar still shows it
    settings::takeOffBar(rice, kWeather, 1);
    EXPECT_TRUE(rice.pluginRequirements.empty());
    EXPECT_TRUE(settings::barsWith(rice, kWeather).empty());
    EXPECT_FALSE(settings::putOnBar(rice, kWeather, 2)); // no such bar: the page says so
}

TEST(PluginShelf, ASettingChangedOnThePageWinsOverTheBarsOwn)
{
    domain::Rice rice = twoBars();
    domain::ConfigField count{.key = "count", .type = domain::ConfigType::Int};
    count.defaultValue = domain::Value{std::int64_t{24}};
    EXPECT_EQ(settings::settingText(settings::pluginSetting(rice, kWeather, count)), "24");
    rice.bars[0].right.push_back(
        {std::string(kWeather), domain::Value{domain::Value::Table{{"count", domain::Value{std::int64_t{30}}}}}});
    EXPECT_EQ(settings::settingText(settings::pluginSetting(rice, kWeather, count)), "30");
    settings::setPluginSetting(rice, kWeather, "count", domain::Value{std::int64_t{12}});
    EXPECT_EQ(settings::settingText(settings::pluginSetting(rice, kWeather, count)), "12");
}

TEST(PluginShelf, WhatIsTypedIsReadAsPeopleWriteIt)
{
    domain::ConfigField number{.key = "n", .type = domain::ConfigType::Float};
    number.min = -90.0;
    number.max = 90.0;
    EXPECT_EQ(settings::settingFrom(number, "-27,59"), domain::Value{-27.59});
    EXPECT_EQ(settings::settingFrom(number, "-27.59"), domain::Value{-27.59});
    for (const std::string_view bad : {"", "91", "nan", "1,2,3", "1.000,5", "a"})
    {
        EXPECT_FALSE(settings::settingFrom(number, bad)) << bad;
    }
}

TEST(PluginShelf, AReasonBecomesPlainWords)
{
    EXPECT_EQ(settings::pluginTrouble("timer: main.luau:3: the callback ran longer than 50 ms"), "slow");
    EXPECT_EQ(settings::pluginTrouble("timer: not enough memory (memory limit of 16 MB)"), "memory");
    EXPECT_EQ(settings::pluginTrouble("the drawing does not compile"), "drawing");
    EXPECT_EQ(settings::pluginTrouble("widget.slint:12: 'Timer' is not allowed in a plugin widget"), "drawing");
    EXPECT_EQ(settings::pluginTrouble("main.luau:1: attempt to call a nil value"), "error");
    EXPECT_EQ(settings::pluginTrouble(""), "");
}

} // namespace
