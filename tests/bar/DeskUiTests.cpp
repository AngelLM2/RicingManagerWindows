// The widgets of the desktop without a desktop: the almanac, the glass, the weather's answers, the person's
// notes.

#include "Almanac.hpp"
#include "Glass.hpp"
#include "Lyrics.hpp"
#include "Material.hpp"
#include "Panel.hpp"
#include "Personal.hpp"
#include "Pictures.hpp"
#include "Prints.hpp"
#include "Water.hpp"
#include "Weather.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <tuple>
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
    data.lyrics = true;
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
    EXPECT_TRUE(back.lyrics);
    EXPECT_FALSE(personalFromJson("{}").lyrics)
        << "nothing is asked of the internet until the person says so";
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

TEST(Lyrics, AreReadInTheOrderTheyAreSung)
{
    const auto lines = rmw::barapp::linesOfLrc(
        "[ar:Somebody]\n[00:12.50] second\r\n[00:03] first\n[00:20.00][00:30.25] twice\n"
        "no time at all\n[00:40.00]\n[00:41.00]\n[xx:yy] odd\n");
    ASSERT_EQ(lines.size(), 5u);
    EXPECT_EQ(lines[0].text, "first");
    EXPECT_DOUBLE_EQ(lines[0].at, 3.0);
    EXPECT_EQ(lines[1].text, "second");
    EXPECT_NEAR(lines[1].at, 12.5, 1e-9);
    EXPECT_EQ(lines[2].text, "twice");
    EXPECT_NEAR(lines[3].at, 30.25, 1e-9);
    EXPECT_TRUE(lines[4].text.empty()) << "quiet, once";
    EXPECT_EQ(rmw::barapp::lineAt(lines, 1.0), -1);
    EXPECT_EQ(rmw::barapp::lineAt(lines, 3.0), 0);
    EXPECT_EQ(rmw::barapp::lineAt(lines, 29.0), 2);
    EXPECT_EQ(rmw::barapp::lineAt(lines, 999.0), 4);
    EXPECT_TRUE(rmw::barapp::linesOfLrc("[00:01.00]\n[00:02.00]").empty()) << "only the music";
    EXPECT_TRUE(rmw::barapp::linesOfLrc("").empty());
}

TEST(Lyrics, AreOfTheSongThatIsAsLong)
{
    const std::string answer = R"([
        {"duration": 180, "syncedLyrics": "[00:01.00] short"},
        {"duration": 241, "syncedLyrics": "[00:01.00] long"},
        {"duration": 241.4, "syncedLyrics": "[00:01.00] long, sent again"},
        {"duration": 240, "syncedLyrics": null, "plainLyrics": "words"},
        {"duration": 236, "syncedLyrics": "[00:01.00] another cut"}, 7])";
    const auto versions = rmw::barapp::versionsFromJson(answer);
    ASSERT_EQ(versions.size(), 3u);
    const auto& found = rmw::barapp::versionFor(versions, 240.4);
    ASSERT_EQ(found.size(), 1u);
    EXPECT_EQ(found[0].text, "long");
    EXPECT_TRUE(rmw::barapp::versionFor(versions, 300.0).empty()) << "its words would come at the wrong time";
    EXPECT_EQ(rmw::barapp::versionFor(versions, 0.0).size(), 1u) << "nobody knows how long it is yet";
    for (const char* bad : {"", "{}", "[1, 2]", R"([{"syncedLyrics": 3}])", "[{"})
    {
        EXPECT_TRUE(rmw::barapp::versionsFromJson(bad).empty()) << bad;
    }
}

TEST(Lyrics, AreAskedForByTheSongsOwnName)
{
    using rmw::barapp::plainTitle;
    EXPECT_EQ(plainTitle("A Song (Official Video)"), "A Song");
    EXPECT_EQ(plainTitle("A Song [HD] (feat. Somebody)"), "A Song");
    EXPECT_EQ(plainTitle("A Song - 2011 Remaster"), "A Song");
    EXPECT_EQ(plainTitle("Somebody - A Song | Channel"), "Somebody - A Song");
    EXPECT_EQ(plainTitle("Somebody - Alive"), "Somebody - Alive") << "not \"live\"";
    EXPECT_EQ(plainTitle("A Song (Part Two)"), "A Song (Part Two)");
    EXPECT_EQ(plainTitle("(Official Video)"), "(Official Video)") << "never nothing";
    EXPECT_EQ(rmw::barapp::plainArtist("SomebodyVEVO"), "Somebody");
    EXPECT_EQ(rmw::barapp::plainArtist("Somebody - Topic"), "Somebody");
    EXPECT_EQ(rmw::barapp::plainArtist("VEVO"), "VEVO");
}

TEST(Material, WordsAreReadOnEveryOne)
{
    using rmw::barapp::Finish;
    using rmw::barapp::Material;
    constexpr int kWidth = 120;
    constexpr int kHeight = 60;
    for (const auto material : {Material::Glass, Material::Crystal, Material::Smoke, Material::Metal,
                                Material::Pearl, Material::Aero, Material::Solid})
    {
        for (const rmw::domain::Color behind :
             {rmw::domain::Color{20, 24, 60, 255}, {240, 236, 228, 255}, {180, 90, 140, 255}})
        {
            const Finish finish{material, {30, 30, 46, 255}, 0.5, 16.0, 1.0};
            const auto ground = rmw::barapp::groundOf(finish, behind);
            EXPECT_GT(contrastOf(inkOver(ground), ground), 4.0) << static_cast<int>(material);
            std::vector<float> rgb;
            for (int i = 0; i < kWidth * kHeight; ++i)
            {
                rgb.insert(rgb.end(), {static_cast<float>(behind.r), static_cast<float>(behind.g),
                                       static_cast<float>(behind.b)});
            }
            rmw::barapp::lay(rgb, kWidth, kHeight, finish, behind);
            EXPECT_TRUE(std::ranges::all_of(rgb, [](float c) { return c >= 0.0F && c <= 255.0F; }));
            const auto at = [&](int x, int y) {
                const auto i = static_cast<std::size_t>(((y * kWidth) + x) * 3);
                return rgb[i] + rgb[i + 1] + rgb[i + 2];
            };
            EXPECT_GT(at(kWidth / 2, 0) + 0.5F, at(kWidth / 2, kHeight / 2))
                << "light falls on its upper edge: " << static_cast<int>(material);
            // What it is on the whole is what it looks like in the middle.
            const float said =
                static_cast<float>(ground.r) + static_cast<float>(ground.g) + static_cast<float>(ground.b);
            EXPECT_NEAR(at(kWidth / 2, (kHeight * 2) / 3), said, 150.0F) << static_cast<int>(material);
        }
    }
    // Too few numbers, or no room: nothing is touched.
    std::vector<float> few(9, 1.0F);
    rmw::barapp::lay(few, 40, 40, {}, {});
    rmw::barapp::lay(few, 0, 3, {}, {});
    EXPECT_EQ(few, std::vector<float>(9, 1.0F));
}

TEST(Prints, LieOnNothing)
{
    using rmw::domain::DeskSize;
    for (const auto& [size, width, height] :
         {std::tuple{DeskSize::Small, 156, 156}, {DeskSize::Medium, 328, 156}, {DeskSize::Large, 328, 328}})
    {
        const auto places = rmw::barapp::printPlaces(size);
        ASSERT_FALSE(places.empty());
        rmw::providers::IconPixels red{40, 40, {}};
        for (int i = 0; i < 1600; ++i)
        {
            red.rgba.insert(red.rgba.end(), {220, 20, 20, 255});
        }
        // No photo for the first ones: paper all the same.
        std::vector<rmw::providers::IconPixels> photos(places.size());
        photos.back() = red;
        const auto sheet = rmw::barapp::layPrints(width, height, 1.0, places, photos, {90, 120, 200, 255});
        ASSERT_EQ(sheet.rgba.size(), static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
        const auto at = [&](double x, double y) {
            const auto i = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                            static_cast<std::size_t>(x)) *
                           4;
            return std::array{sheet.rgba[i], sheet.rgba[i + 1], sheet.rgba[i + 2], sheet.rgba[i + 3]};
        };
        EXPECT_EQ(at(width - 1.0, 0.0)[3], 0) << "the desktop shows around them";
        const auto& top = places.back();
        const auto middle = at(top.x, top.y - (top.height * 0.08));
        EXPECT_GT(middle[0], 180);
        EXPECT_LT(middle[1], 60);
        EXPECT_EQ(middle[3], 255);
        const auto foot = at(top.x, top.y + (top.height * 0.44));
        EXPECT_GT(foot[1], 210) << "paper below the photo";
    }
}

TEST(Prints, GrowWithTheirWidgetAndStayInIt)
{
    using rmw::domain::DeskSize;
    const auto own = rmw::barapp::printPlaces(DeskSize::Medium);
    const auto same = rmw::barapp::printPlaces(DeskSize::Medium, 328.0, 156.0);
    ASSERT_EQ(same.size(), own.size());
    EXPECT_DOUBLE_EQ(same[0].x, own[0].x);
    EXPECT_DOUBLE_EQ(same[0].width, own[0].width);
    const auto wide = rmw::barapp::printPlaces(DeskSize::Medium, 656.0, 234.0);
    EXPECT_NEAR(wide[0].width, own[0].width * 1.5, 1e-9);
    EXPECT_NEAR(wide[0].x, 82.0 + (own[0].x * 1.5), 1e-9) << "in the middle";
    for (const auto& place : wide)
    {
        EXPECT_GT(place.y - (place.height / 2.0), 0.0);
        EXPECT_LT(place.y + (place.height / 2.0), 234.0);
    }
}

TEST(Water, RisesInItsHeart)
{
    using rmw::barapp::WaterVessel;
    for (const auto kind : {WaterVessel::Kind::Heart, WaterVessel::Kind::Drop})
    {
        const WaterVessel vessel(kind, 96);
        const auto blueIn = [&](double part) {
            const auto picture = vessel.with(part, 0.0, 0.7, {20, 90, 250, 255}, {255, 255, 255, 255});
            int count = 0;
            for (std::size_t i = 0; i + 3 < picture.rgba.size(); i += 4)
            {
                count += picture.rgba[i + 3] > 200 && picture.rgba[i + 2] > picture.rgba[i] + 40 ? 1 : 0;
            }
            return count;
        };
        const int none = blueIn(0.0);
        const int half = blueIn(0.5);
        const int full = blueIn(1.0);
        EXPECT_EQ(none, 0);
        EXPECT_GT(half, 500);
        EXPECT_GT(full, half + 500);
        const auto picture = vessel.with(1.0, 0.0, 0.7, {20, 90, 250, 255}, {255, 255, 255, 255});
        EXPECT_EQ(picture.rgba[3], 0) << "nothing outside";
        const auto alpha = [&](int x, int y) {
            return picture.rgba[(static_cast<std::size_t>((y * 96) + x) * 4) + 3];
        };
        EXPECT_EQ(alpha(30, 50), alpha(65, 50)) << "both sides alike";
        EXPECT_GT(alpha(48, 60), 200);
    }
}

TEST(Colors, StandOutOnlyAsFarAsTheyMust)
{
    using rmw::barapp::standingOut;
    const rmw::domain::Color black{0, 0, 0, 255};
    const rmw::domain::Color white{255, 255, 255, 255};
    EXPECT_EQ(standingOut({250, 200, 90, 255}, black, white, 5.0), (rmw::domain::Color{250, 200, 90, 255}));
    const auto lifted = standingOut({40, 10, 60, 255}, black, white, 5.0);
    EXPECT_GE(contrastOf(lifted, black), 5.0);
    EXPECT_GT(lifted.b, lifted.g) << "still that color";
}

TEST(Panel, ACutOutRunsIntoTheEdge)
{
    // 60 x 30 in a picture of 100 x 50, its edge at the top.
    rmw::barapp::CropFrame frame;
    frame.resize(60, 30, 1);
    const auto buffer = frame.drawn();
    std::ranges::fill(buffer, slint::Rgb8Pixel{200, 0, 0});
    frame.painted({0, 0, 60, 30});
    rmw::barapp::CropFrame::Shape shape;
    shape.width = 60;
    shape.height = 30;
    shape.radius = 10;
    shape.ears = 8;
    std::vector<std::uint32_t> out(100 * 50);
    frame.compose(out, 100, 50, 20, 0, shape);
    const auto alpha = [&](int x, int y) { return out[static_cast<std::size_t>((y * 100) + x)] >> 24U; };
    EXPECT_EQ(alpha(20, 0), 255U) << "square at the edge";
    EXPECT_GT(alpha(17, 0), 128U) << "and running into it";
    EXPECT_EQ(alpha(8, 0), 0U);
    EXPECT_EQ(alpha(13, 7), 0U);
    EXPECT_EQ(alpha(20, 29), 0U) << "round below";
    EXPECT_EQ(alpha(50, 15), 255U);
    // Behind the edge nothing hangs out of it.
    std::ranges::fill(out, 0U);
    frame.compose(out, 100, 50, 20, -34, shape);
    EXPECT_TRUE(std::ranges::all_of(out, [](std::uint32_t pixel) { return (pixel >> 24U) == 0; }));
}

} // namespace
