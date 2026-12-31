#include "rmw/domain/RiceParser.hpp"
#include "rmw/domain/RiceWriter.hpp"
#include "rmw/modules/Export.hpp"

#include <gtest/gtest.h>

#include <string>

namespace
{

using rmw::json::Json;
using rmw::modules::CapturedLook;
using rmw::modules::exportRice;
using rmw::modules::tomlString;

std::string extensionOf(std::string_view path)
{
    if (path.ends_with("TranscodedWallpaper"))
    {
        return "jpg"; // by content
    }
    const auto dot = path.rfind('.');
    return dot == std::string_view::npos ? std::string() : std::string(path.substr(dot + 1));
}

CapturedLook sampleLook()
{
    CapturedLook look;
    look.appearance = {{"appsLight", false},
                       {"systemLight", false},
                       {"accent", "#7AA2F7"},
                       {"transparency", true},
                       {"accentOnTaskbar", true}};
    look.taskbar = {{"alignment", 0}, {"taskView", 0}, {"search", 1}, {"autohide", false}};
    look.cursors = {{"Arrow", {{"type", "expand"}, {"data", R"(%SystemRoot%\cursors\aero_arrow.cur)"}}},
                    {"Wait", {{"type", "expand"}, {"data", R"(C:\Packs\Neon\busy.ANI)"}}},
                    {"Help", nullptr},
                    {"Hand", {{"type", "string"}, {"data", R"(C:\x\link.png)"}}},
                    {"size", 48}};
    look.monitors = {{"", "AAA-1", "Main", true, 0, 0, 2560, 1440},
                     {"", "BBB-2", "Side", false, -1920, 0, 0, 1080}};
    look.wallpaper = {{"monitor:AAA-1", {{"file", R"(C:\Users\me\Pictures\city "night".jpg)"}}},
                      {"monitor:BBB-2", {{"file", ""}}},
                      {"position", 3},
                      {"background", "#1A1B26"},
                      {"slideshow", nullptr},
                      {"backgroundType", 0}};
    return look;
}

TEST(Export, RoundTripsThroughTheParser)
{
    const auto exported = exportRice("My desk", sampleLook(), extensionOf);
    ASSERT_TRUE(exported.has_value());
    rmw::domain::Diagnostics diagnostics;
    const auto rice = rmw::domain::parseRice(exported->toml, diagnostics);
    ASSERT_TRUE(rice.has_value()) << rice.error().toString() << "\n" << exported->toml;
    for (const auto& d : diagnostics.all())
    {
        ADD_FAILURE() << d.toString("rice.toml") << "\n" << exported->toml;
    }

    EXPECT_EQ(rice->meta.name, "My desk");
    EXPECT_EQ(rice->appearance->mode, rmw::domain::ThemeMode::Dark);
    EXPECT_EQ(rice->appearance->accent->toHex(), "#7AA2F7");
    EXPECT_EQ(rice->taskbar->alignment, rmw::domain::TaskbarAlignment::Left);
    EXPECT_EQ(rice->taskbar->search, rmw::domain::TaskbarSearch::Icon);
    ASSERT_EQ(rice->cursors->map.size(), 2u); // the .png "cursor" is left out
    const auto busy = std::ranges::find(rice->cursors->map, rmw::domain::CursorRole::Busy,
                                        &rmw::domain::CursorAssignment::role);
    ASSERT_NE(busy, rice->cursors->map.end());
    EXPECT_EQ(busy->file, "busy.ani");
    EXPECT_EQ(rice->cursors->size, 48u);
    ASSERT_EQ(rice->wallpaper->monitors.size(), 2u);
    EXPECT_EQ(rice->wallpaper->monitors[0].match.edidKey, "AAA-1");
    EXPECT_EQ(rice->wallpaper->monitors[0].fit, rmw::domain::WallpaperFit::Fit);
    EXPECT_EQ(rice->wallpaper->monitors[1].kind, rmw::domain::WallpaperKind::Color);

    ASSERT_EQ(exported->files.size(), 3u);
    EXPECT_EQ(exported->files[0].relative, "assets/cursors/normal.cur");
    EXPECT_EQ(exported->files[2].relative, "assets/wallpaper/1.jpg");
    EXPECT_FALSE(exported->notes.empty()); // the skipped .png
}

TEST(Export, LightAppsUnderADarkTaskbarStayThatWay)
{
    // Windows 10 comes so: "My look" was saved dark, and applying it turned every app dark.
    const auto modeOf = [](bool apps, bool system) {
        CapturedLook look;
        look.appearance = {{"appsLight", apps}, {"systemLight", system}};
        const auto exported = exportRice("Mine", look, extensionOf);
        rmw::domain::Diagnostics diagnostics;
        const auto rice = rmw::domain::parseRice(exported->toml, diagnostics);
        return rice->appearance->mode;
    };
    EXPECT_EQ(modeOf(true, false), rmw::domain::ThemeMode::Mixed);
    EXPECT_EQ(modeOf(true, true), rmw::domain::ThemeMode::Light);
    EXPECT_EQ(modeOf(false, false), rmw::domain::ThemeMode::Dark);
    EXPECT_EQ(modeOf(false, true), rmw::domain::ThemeMode::Dark);
}

TEST(Export, SlideshowAndSpan)
{
    CapturedLook look;
    look.monitors = sampleLook().monitors;
    look.wallpaper = {
        {"slideshow",
         {{"items", {R"(C:\p\a.jpg)", R"(C:\p\b.png)"}}, {"shuffle", true}, {"intervalMs", 60000}}},
        {"position", 4}};
    auto exported = exportRice("Slides", look, extensionOf);
    ASSERT_TRUE(exported.has_value());
    rmw::domain::Diagnostics diagnostics;
    auto rice = rmw::domain::parseRice(exported->toml, diagnostics);
    ASSERT_TRUE(rice.has_value()) << exported->toml;
    EXPECT_EQ(rice->wallpaper->monitors[0].kind, rmw::domain::WallpaperKind::Slideshow);
    EXPECT_EQ(rice->wallpaper->monitors[0].intervalSeconds, 60u);
    EXPECT_EQ(exported->files.size(), 2u);

    look.wallpaper = {
        {"monitor:AAA-1",
         {{"file", R"(C:\Users\me\AppData\Roaming\Microsoft\Windows\Themes\TranscodedWallpaper)"}}},
        {"monitor:BBB-2",
         {{"file", R"(C:\Users\me\AppData\Roaming\Microsoft\Windows\Themes\TranscodedWallpaper)"}}},
        {"position", 5}};
    exported = exportRice("Wide", look, extensionOf);
    ASSERT_TRUE(exported.has_value());
    rice = rmw::domain::parseRice(exported->toml, diagnostics);
    ASSERT_TRUE(rice.has_value()) << exported->toml;
    EXPECT_EQ(rice->wallpaper->layout, rmw::domain::WallpaperLayout::Span);
    EXPECT_EQ(exported->files.size(), 1u);
}

TEST(Export, TomlStringsEscapeEverything)
{
    EXPECT_EQ(tomlString(R"(a"b\c)"), R"("a\"b\\c")");
    EXPECT_EQ(tomlString(std::string("x\ny\x01")), "\"x\\ny\\u0001\"");
    EXPECT_EQ(tomlString("夜景"), "\"夜景\"");
    EXPECT_FALSE(exportRice("", CapturedLook{}, extensionOf).has_value());
}

TEST(ExportTest, APackOfSoundsGoesByItsName)
{
    rmw::domain::Diagnostics diagnostics;
    const auto applied = rmw::domain::parseRice("schema = 1\n[meta]\nname = \"Applied\"\n[sounds]\npack = \"aero\"\n"
                                                "[sounds.events]\nmail = \"assets/sounds/letter.wav\"\nbeep = \"\"\n",
                                                diagnostics);
    ASSERT_TRUE(applied.has_value()) << applied.error().message();
    // As Windows alone would be written down: a file for every event.
    auto look = rmw::domain::parseRice("schema = 1\n[meta]\nname = \"Mine\"\n[sounds.events]\n"
                                       "mail = \"assets/sounds/mail.wav\"\nunlock = \"assets/sounds/unlock.wav\"\n",
                                       diagnostics);
    ASSERT_TRUE(look.has_value());
    const auto files = rmw::modules::addOwnLook(*look, *applied);
    EXPECT_EQ(files, std::vector<std::string>{"assets/sounds/letter.wav"});
    const std::string written = rmw::domain::writeRice(*look);
    EXPECT_NE(written.find("pack = \"aero\""), std::string::npos) << written;
    EXPECT_EQ(written.find("unlock.wav"), std::string::npos) << written;
    ASSERT_TRUE(look->sounds.has_value());
    EXPECT_EQ(look->sounds->events.size(), 2u);
}

TEST(ExportTest, WhatIsOursOnTheScreenGoesAlong)
{
    rmw::domain::Diagnostics diagnostics;
    const auto applied = rmw::domain::parseRice(R"toml(
schema = 1
[meta]
name = "Applied"
[palette]
night = "#101020"
[cursors]
style = "heart"
fill = "palette.night"
[icons.apps]
"firefox.exe" = "assets/icons/fox.ico"
[[wallpaper.monitor]]
match = "all"
kind = "video"
source = "assets/loop.mp4"
fallback_image = "assets/loop.png"
[[bar]]
style = "dock"
background = { kind = "acrylic", tint = "palette.night" }
[[widget]]
kind = "clock"
[pet]
coat = "gray"
[island]
)toml",
                                                diagnostics);
    ASSERT_TRUE(applied.has_value()) << applied.error().message();
    // As Windows alone would be written down: a still picture, its taskbar in auto-hide (by our bar).
    auto look = rmw::domain::parseRice("schema = 1\n[meta]\nname = \"Mine\"\n[taskbar]\nautohide = true\n[cursors]\n"
                                       "source = \"assets/cursors\"\nsize = 48\n",
                                       diagnostics);
    ASSERT_TRUE(look.has_value());
    const auto files = rmw::modules::addOwnLook(*look, *applied);
    EXPECT_EQ(files, (std::vector<std::string>{"assets/loop.mp4", "assets/loop.png", "assets/icons/fox.ico"}));
    EXPECT_EQ(look->meta.name, "Mine");
    EXPECT_EQ(look->bars.size(), 1u);
    EXPECT_EQ(look->widgets.size(), 1u);
    EXPECT_TRUE(look->pet.has_value());
    EXPECT_TRUE(look->island.has_value());
    EXPECT_FALSE(look->taskbar && look->taskbar->autohide.has_value()) << "our bar's doing, not the person's";
    ASSERT_TRUE(look->cursors.has_value());
    EXPECT_EQ(look->cursors->style, rmw::domain::CursorStyle::Heart);
    EXPECT_EQ(look->cursors->size, 48u) << "the size is the person's";
    // What comes out of it reads, colors by their names and all.
    const std::string written = rmw::domain::writeRice(*look);
    const auto again = rmw::domain::parseRice(written, diagnostics);
    ASSERT_TRUE(again.has_value()) << written;
    EXPECT_NE(written.find("palette.night"), std::string::npos);
}

} // namespace
