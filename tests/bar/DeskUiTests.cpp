// The widgets of the desktop without a desktop: the almanac, the glass, the weather's answers, the person's
// notes.

#include "Almanac.hpp"
#include "Glass.hpp"
#include "Personal.hpp"
#include "Pictures.hpp"
#include "Weather.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace
{

using namespace rmw::barapp;
using namespace std::chrono;

TEST(Almanac, TheMonthStartsOnTheRightDay)
{
    const auto month = monthOf(year{2026} / 12 / 31, 0);
    EXPECT_EQ(month[0].day, 29u);
    EXPECT_TRUE(month[0].faint);
    EXPECT_EQ(month[2].day, 1u);
    EXPECT_FALSE(month[2].faint);
    EXPECT_TRUE(month[32].today);
    EXPECT_EQ(month[32].day, 31u);
    EXPECT_EQ(monthOf(year{2026} / 12 / 31, 1)[1].day, 1u) << "from Monday";
}

TEST(Almanac, TheMoonIsFullWhenItIs)
{
    const auto off = [](sys_seconds when, double wanted) {
        double apart = moonAge(when) - wanted;
        apart -= std::round(apart);
        return std::abs(apart) * 29.53 * 24.0; // hours
    };
    EXPECT_LT(off(sys_days(year{2026} / 1 / 3) + hours(10), 0.5), 3.0);
    EXPECT_LT(off(sys_days(year{2026} / 12 / 24) + hours(1), 0.5), 3.0);
    EXPECT_LT(off(sys_days(year{2026} / 8 / 12) + hours(17), 0.0), 3.0);
    EXPECT_NEAR(moonLight(0.5), 1.0, 1e-9);
    EXPECT_NEAR(moonLight(0.0), 0.0, 1e-9);
    EXPECT_EQ(moonName(0.5, false), "Full moon");
    EXPECT_EQ(moonName(0.99, false), "New moon");
}

TEST(Almanac, ReadsADayAsPeopleWriteIt)
{
    const year_month_day today = year{2026} / 12 / 31;
    EXPECT_EQ(readDay("1/3/2027", today, true), year{2027} / 3 / 1);
    EXPECT_EQ(readDay("1/3/2027", today, false), year{2027} / 1 / 3);
    EXPECT_EQ(readDay("01/03", today, true), year{2027} / 3 / 1) << "the next one";
    EXPECT_EQ(readDay("31/12", today, true), today);
    EXPECT_EQ(readDay("2027-02-28", today, true), year{2027} / 2 / 28);
    EXPECT_FALSE(readDay("30/2/2027", today, true).has_value());
    EXPECT_FALSE(readDay("soon", today, true).has_value());
    EXPECT_EQ(daysBetween(today, year{2027} / 1 / 2), 2);
}

TEST(Glass, ABarShowsItWhereItIsClear)
{
    // 40 x 20, corners of 8: half clear black on the left, opaque red on the right.
    constexpr std::size_t kWidth = 40;
    constexpr std::size_t kHeight = 20;
    std::vector<std::uint32_t> bar(kWidth * kHeight);
    for (std::size_t i = 0; i < bar.size(); ++i)
    {
        bar[i] = i % kWidth < kWidth / 2 ? 0x80000000U : 0xFFFF0000U;
    }
    const std::vector<std::uint32_t> behind(bar.size(), 0xFF4080C0U);
    const auto shown = rmw::barapp::overGlass(bar, behind, kWidth, kHeight, 8.0);
    ASSERT_EQ(shown.size(), bar.size());
    const auto at = [&](std::size_t x, std::size_t y) { return shown[(y * kWidth) + x]; };
    EXPECT_EQ(at(12, 10), 0xFF204060U) << "half of what is behind";
    EXPECT_EQ(at(30, 10), 0xFFFF0000U) << "nothing shows through";
    EXPECT_EQ(at(0, 0), 0x80000000U) << "past the corner there is no glass";
    // Less than it needs: nothing of what is not there is read.
    EXPECT_EQ(rmw::barapp::overGlass(std::span(bar).first(10), behind, kWidth, kHeight, 8.0),
              std::vector<std::uint32_t>(bar.size()));
}

TEST(Glass, IsTheColorOfWhatIsBehindIt)
{
    SmallPicture picture;
    picture.width = 40;
    picture.height = 20;
    for (int i = 0; i < 800; ++i)
    {
        const bool left = i % 40 < 20;
        picture.rgb.insert(picture.rgb.end(), {static_cast<std::uint8_t>(left ? 200 : 20), 40,
                                               static_cast<std::uint8_t>(left ? 20 : 200)});
    }
    const GlassPicture glass(picture, 2.0);
    const auto left = glass.mean({0.0, 0.0, 0.3, 1.0});
    const auto right = glass.mean({0.7, 0.0, 1.0, 1.0});
    EXPECT_GT(left.r, 170);
    EXPECT_GT(right.b, 170);
    const slint::Image seen = glass.behind({0.0, 0.0, 1.0, 1.0}, 30, 10);
    EXPECT_EQ(seen.size().width, 30u);
    EXPECT_TRUE(GlassPicture().empty());
    EXPECT_EQ(GlassPicture().behind({}, 10, 10).size().width, 0u);

    const auto colors = colorsOf(picture, 6);
    ASSERT_GE(colors.size(), 2u) << "one of each half";
    EXPECT_LE(colors.size(), 6u);
    EXPECT_GT(contrastOf(inkOver({250, 250, 240, 255}), {250, 250, 240, 255}), 7.0);
    EXPECT_GT(contrastOf(inkOver({10, 12, 30, 255}), {10, 12, 30, 255}), 7.0);
}

TEST(Pictures, AreCutToTheirPlace)
{
    rmw::providers::IconPixels wide;
    wide.width = 40;
    wide.height = 10;
    wide.rgba.assign(40 * 10 * 4, 255);
    auto square = cropped(wide, 20, 20);
    EXPECT_EQ(square.width, 20);
    EXPECT_EQ(square.height, 20);
    roundCorners(square, 8.0);
    EXPECT_EQ(square.rgba[3], 0) << "its corner is clear";
    EXPECT_EQ(square.rgba[(((10 * 20) + 10) * 4) + 3], 255);
    const auto moon = moonPicture(48, 0.5);
    ASSERT_EQ(moon.rgba.size(), std::size_t{48} * 48 * 4);
    const auto dark = moonPicture(48, 0.0);
    const std::size_t middle = ((24 * 48) + 24) * 4;
    EXPECT_GT(moon.rgba[middle], dark.rgba[middle] + 80);
    // The first quarter is lit on the right.
    const auto quarter = moonPicture(48, 0.25);
    EXPECT_GT(quarter.rgba[((24 * 48) + 40) * 4], quarter.rgba[((24 * 48) + 8) * 4] + 60);
}

TEST(Weather, ReadsTheAnswers)
{
    const auto now = weatherFromJson(
        R"({"current": {"time": "2026-12-31T23:45", "temperature_2m": 21.4, "weather_code": 2, "is_day": 0},
        "hourly": {"time": ["2026-12-31T22:00", "2027-01-01T00:00", "2027-01-01T01:00", "2027-01-01T02:00", "2027-01-01T03:00"],
                   "temperature_2m": [22, 20.6, 20, 19, 18.2], "weather_code": [2, 3, 3, 3, 61], "is_day": [0, 0, 0, 0, 0]},
        "daily": {"temperature_2m_max": [27.1, 28], "temperature_2m_min": [17.9, 18]}})");
    ASSERT_TRUE(now.known);
    EXPECT_NEAR(now.degrees, 21.4, 1e-6);
    EXPECT_NEAR(now.highest, 27.1, 1e-6);
    ASSERT_EQ(now.hours.size(), 2u) << "every third hour from the next one";
    EXPECT_EQ(now.hours[0].hour, 0);
    EXPECT_EQ(now.hours[1].hour, 3);
    EXPECT_EQ(weatherIcon(now.hours[1].code, false), "rain");
    EXPECT_EQ(weatherIcon(0, false), "moon");
    for (const char* bad : {"", "[]", "{}", R"({"current": 3})", R"({"current": {"temperature_2m": "x"}})"})
    {
        EXPECT_FALSE(weatherFromJson(bad).known) << bad;
        EXPECT_TRUE(placesFromJson(bad).empty()) << bad;
    }
    const auto places = placesFromJson(
        R"({"results": [{"name": "Lisboa", "admin1": "Lisboa", "country": "Portugal", "latitude": 38.7, "longitude": -9.1}, {"name": "Nowhere"}]})");
    ASSERT_EQ(places.size(), 1u);
    EXPECT_EQ(places[0].name, "Lisboa, Portugal");
}

TEST(Personal, WhatIsWrittenComesBack)
{
    PersonalData data;
    data.habits = {{"Read \"10\" pages", {"2026-12-30", "2026-12-31"}}};
    data.tasks = {{"Caf\u00E9", true}, {"Call", false}};
    data.countdowns[1] = {"Trip", "2027-02-11", "2026-12-31"};
    data.notes[0] = "One step\nat a time";
    data.place = WeatherPlace{"Lisboa", 38.7, -9.1};
    data.water = 3;
    data.waterDay = "2026-12-31";
    const PersonalData back = personalFromJson(personalToJson(data));
    ASSERT_EQ(back.habits.size(), 1u);
    EXPECT_EQ(back.habits[0].days.size(), 2u);
    ASSERT_EQ(back.tasks.size(), 2u);
    EXPECT_TRUE(back.tasks[0].done);
    EXPECT_EQ(back.countdowns.at(1).title, "Trip");
    EXPECT_EQ(back.notes.at(0), "One step\nat a time");
    ASSERT_TRUE(back.place.has_value());
    EXPECT_NEAR(back.place->latitude, 38.7, 1e-9);
    EXPECT_EQ(back.water, 3);
    // Written by hand, badly: what can be read is.
    const PersonalData odd = personalFromJson(
        R"({"habits": [{"name": ""}, 7, {"name": "ok", "days": [1, "2026-01-01"]}], "tasks": "none", "water": {"goal": 900}, "place": {"latitude": 999, "longitude": 0}})");
    ASSERT_EQ(odd.habits.size(), 1u);
    EXPECT_EQ(odd.habits[0].days.size(), 1u);
    EXPECT_TRUE(odd.tasks.empty());
    EXPECT_EQ(odd.waterGoal, 30);
    EXPECT_FALSE(odd.place.has_value());
    EXPECT_TRUE(personalFromJson("not json").tasks.empty());
}

} // namespace
