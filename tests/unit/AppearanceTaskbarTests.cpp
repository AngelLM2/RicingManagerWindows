#include "FakePorts.hpp"
#include "TempDir.hpp"

#include "rmw/engine/RiceEngine.hpp"
#include "rmw/modules/Appearance.hpp"
#include "rmw/modules/Taskbar.hpp"

#include <gtest/gtest.h>

#include <optional>

namespace
{

using namespace rmw::modules;
using rmw::engine::Json;
using rmw::test::FakeRegistry;
using rmw::test::FakeShell;
using rmw::test::FakeThemeApi;

constexpr std::string_view kPersonalize = R"(Software\Microsoft\Windows\CurrentVersion\Themes\Personalize)";
constexpr std::string_view kDwm = R"(Software\Microsoft\Windows\DWM)";
constexpr std::string_view kAdvanced = R"(Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced)";
constexpr std::string_view kSearch = R"(Software\Microsoft\Windows\CurrentVersion\Search)";

class NoAssets final : public rmw::engine::IAssetSink
{
public:
    rmw::Result<std::filesystem::path> fromPackage(std::string_view) override
    {
        return rmw::fail(rmw::ErrorCode::Unsupported, "no assets");
    }
    rmw::Result<std::vector<std::byte>> readPackageFile(std::string_view, std::uint64_t) override
    {
        return rmw::fail(rmw::ErrorCode::Unsupported, "no assets");
    }
    rmw::Result<std::vector<std::string>> listPackageFolder(std::string_view) override
    {
        return rmw::fail(rmw::ErrorCode::Unsupported, "no assets");
    }
    rmw::Result<std::filesystem::path> fromBytes(std::span<const std::byte>, std::string_view) override
    {
        return rmw::fail(rmw::ErrorCode::Unsupported, "no assets");
    }
    rmw::Result<std::filesystem::path> fromSystem(const std::filesystem::path&, std::string_view) override
    {
        return rmw::fail(rmw::ErrorCode::Unsupported, "no assets");
    }
};

rmw::domain::TimeOfDay at(int hour, int minute = 0)
{
    return {static_cast<std::uint8_t>(hour), static_cast<std::uint8_t>(minute)};
}

// ---- appearance ---------------------------------------------------------------------------------

TEST(Appearance, RiceBecomesFields)
{
    rmw::domain::Rice rice;
    rice.appearance = rmw::domain::AppearanceConfig{};
    rice.appearance->mode = rmw::domain::ThemeMode::Dark;
    rice.appearance->accent = rmw::domain::Color{0x7a, 0xa2, 0xf7, 0xff};
    rice.appearance->accentOnTaskbar = true;
    NoAssets assets;
    const auto desired = AppearanceLogic().desiredFromRice(rice, assets);
    ASSERT_TRUE(desired.has_value());
    EXPECT_EQ(
        *desired,
        (Json{{"appsLight", false},
              {"systemLight", false},
              {"accent", "#7AA2F7"},
              {"accentOnTaskbar", true},
              {"theme", "ricing-manager"}})); // the look goes through our managed theme

    // How Windows 10 comes: light apps under a dark taskbar.
    rice.appearance->mode = rmw::domain::ThemeMode::Mixed;
    const auto mixed = AppearanceLogic().desiredFromRice(rice, assets);
    EXPECT_EQ(mixed->at("appsLight"), true);
    EXPECT_EQ(mixed->at("systemLight"), false);

    rice.appearance->mode = rmw::domain::ThemeMode::System;
    EXPECT_FALSE(AppearanceLogic().desiredFromRice(rice, assets)->contains("appsLight"));
    EXPECT_TRUE(AppearanceLogic().desiredFromRice(rmw::domain::Rice{}, assets)->empty());
}

TEST(Appearance, ScheduleFollowsTheClock)
{
    rmw::domain::Rice rice;
    rice.appearance = rmw::domain::AppearanceConfig{};
    rice.appearance->mode = rmw::domain::ThemeMode::Schedule;
    rice.appearance->schedule = rmw::domain::AppearanceSchedule{at(7), at(19)};
    NoAssets assets;
    EXPECT_EQ(AppearanceLogic([] { return at(12); }).desiredFromRice(rice, assets)->at("appsLight"), true);
    EXPECT_EQ(AppearanceLogic([] { return at(19); }).desiredFromRice(rice, assets)->at("appsLight"), false);
    EXPECT_EQ(AppearanceLogic([] { return at(6, 59); }).desiredFromRice(rice, assets)->at("appsLight"),
              false);

    // A light period that crosses midnight (night-shift workers).
    const rmw::domain::AppearanceSchedule night{at(22), at(6)};
    EXPECT_TRUE(isLightPeriod(night, at(23)));
    EXPECT_TRUE(isLightPeriod(night, at(2)));
    EXPECT_FALSE(isLightPeriod(night, at(12)));
}

TEST(Appearance, CaptureUsesWindowsDefaultsForMissingValues)
{
    FakeRegistry registry;
    FakeShell shell;
    FakeThemeApi theme(registry);
    AppearanceSystem system(registry, shell, theme);
    const auto captured = system.capture();
    ASSERT_TRUE(captured.has_value());
    EXPECT_EQ(captured->state, (Json{{"appsLight", true},
                                     {"systemLight", true},
                                     {"transparency", true},
                                     {"accentOnTaskbar", false},
                                     {"accent", "#0078D4"},
                                     {"theme", nullptr}}));
}

TEST(Appearance, ModeAndAccentGoThroughTheManagedTheme)
{
    FakeRegistry registry;
    registry.setDword(kDwm, "ColorizationColor", 0xC4112233);
    FakeShell shell;
    FakeThemeApi theme(registry);
    AppearanceSystem system(registry, shell, theme);

    ASSERT_TRUE(system.apply({{"systemLight", false}}));
    ASSERT_EQ(theme.applied.size(), 1u);
    // Fields not asked for keep their current value in the generated theme.
    EXPECT_EQ(theme.applied[0], (rmw::ports::ThemeLook{true, false, 0xC4112233}));

    ASSERT_TRUE(system.apply({{"accent", "#7aa2f7"}, {"transparency", false}}));
    EXPECT_EQ(theme.applied[1].colorizationArgb, 0xC47AA2F7u);
    EXPECT_EQ(registry.dword(kPersonalize, "EnableTransparency"), 0u);
    EXPECT_EQ(shell.broadcasts.back(), "ImmersiveColorSet");

    EXPECT_FALSE(system.apply({{"accent", "blue"}}).has_value());
    EXPECT_FALSE(system.apply({{"appsLight", 1}}).has_value());
}

TEST(Appearance, ThemeFailureFallsBackForModeButNotForAccent)
{
    FakeRegistry registry;
    FakeShell shell;
    FakeThemeApi theme(registry);
    theme.fail = true;
    AppearanceSystem system(registry, shell, theme);

    ASSERT_TRUE(system.apply({{"appsLight", false}, {"systemLight", false}}));
    EXPECT_EQ(registry.dword(kPersonalize, "AppsUseLightTheme"), 0u);
    EXPECT_EQ(shell.broadcasts.back(), "ImmersiveColorSet");

    const auto accent = system.apply({{"accent", "#FF0000"}});
    ASSERT_FALSE(accent.has_value());
    EXPECT_EQ(accent.error().code(), rmw::ErrorCode::Timeout);
}

TEST(Appearance, ARestoreBringsTheUsersThemeBack)
{
    FakeRegistry registry;
    const std::string original = R"(C:\Windows\resources\Themes\dark.theme)";
    registry.values[{R"(Software\Microsoft\Windows\CurrentVersion\Themes)", "CurrentTheme"}] =
        rmw::ports::RegistryValue::fromString(original);
    registry.setDword(kPersonalize, "AppsUseLightTheme", 0);
    registry.setDword(kPersonalize, "SystemUsesLightTheme", 0);
    registry.setDword(kDwm, "ColorizationColor", 0xC4123456);
    FakeShell shell;
    FakeThemeApi theme(registry);
    theme.looks[original] = rmw::ports::ThemeLook{false, false, 0xC4123456};
    AppearanceSystem system(registry, shell, theme);
    const auto before = system.capture();
    ASSERT_TRUE(before.has_value());
    EXPECT_EQ(before->state["theme"], original);

    // A rice: light, another accent; ours is the current theme now.
    const Json rice = {{"appsLight", true}, {"systemLight", true}, {"accent", "#7AA2F7"}, {"theme", "ricing-manager"}};
    ASSERT_TRUE(system.apply(rice));
    const auto after = system.capture();
    ASSERT_TRUE(after.has_value());
    EXPECT_TRUE(AppearanceLogic().fieldEquivalent("theme", rice["theme"], after->state["theme"]));
    EXPECT_FALSE(AppearanceLogic().fieldEquivalent("theme", rice["theme"], before->state["theme"]));

    // The restore: the user's theme file again, and nothing more (it already shows their look).
    const std::size_t looks = theme.applied.size();
    ASSERT_TRUE(system.apply(before->state));
    ASSERT_EQ(theme.files.size(), 1u);
    EXPECT_EQ(theme.files[0], original);
    EXPECT_EQ(theme.applied.size(), looks);
    EXPECT_EQ(registry.dword(kPersonalize, "AppsUseLightTheme"), 0u);

    // A theme Windows will not apply: its look comes back through ours, and it is named the current one.
    Json gone = before->state;
    gone["theme"] = R"(C:\Users\me\deleted.theme)";
    gone["appsLight"] = false;
    ASSERT_TRUE(system.apply(gone));
    EXPECT_EQ(theme.files.size(), 2u);
    EXPECT_EQ(theme.named.back(), gone["theme"].get<std::string>());
}

TEST(Appearance, ATakenThemeWithoutItsAccentStillEndsAsTheUsers)
{
    FakeRegistry registry;
    const std::string original = R"(C:\Windows\resources\Themes\aero.theme)";
    FakeShell shell;
    FakeThemeApi theme(registry);
    // Windows takes the theme but keeps the rice's accent.
    theme.looks[original] = rmw::ports::ThemeLook{true, true, 0xC47AA2F7};
    AppearanceSystem system(registry, shell, theme, std::chrono::milliseconds(0));
    const Json before = {{"appsLight", true}, {"systemLight", true}, {"accent", "#0078D4"}, {"theme", original}};
    ASSERT_TRUE(system.apply(before));
    ASSERT_EQ(theme.files.size(), 1u);
    ASSERT_EQ(theme.applied.size(), 1u); // the look, through ours
    EXPECT_EQ(theme.applied[0].colorizationArgb & 0x00FFFFFFu, 0x0078D4u);
    ASSERT_EQ(theme.named.size(), 1u); // and the user's theme named again
    EXPECT_EQ(theme.named[0], original);
    EXPECT_EQ(system.capture()->state["theme"], original);
}

// The owner's fourth test: "restore goes back to Windows' defaults; that must be the last resort". Until
// v1.8 an original theme of ours (the snapshot taken over an earlier install's rice) or one of the user's
// that was gone became the theme Windows ships, and with it Windows' look. Now its colors come back as
// they were, and the user's theme keeps its name.
TEST(Appearance, AnOriginalThemeOfOursOrGoneNeverBringsWindowsDefaults)
{
    const AppearanceLogic logic;
    const std::string ours = R"(C:\Users\me\AppData\Local\Microsoft\Windows\Themes\RicingManager-2.theme)";
    Json original = {{"appsLight", false}, {"systemLight", false}, {"accent", "#D2691E"}, {"theme", ours}};
    logic.forOriginal(original);
    EXPECT_EQ(original["theme"], ours); // stays ours

    FakeRegistry registry;
    FakeShell shell;
    FakeThemeApi theme(registry);
    AppearanceSystem system(registry, shell, theme, std::chrono::milliseconds(0));
    ASSERT_TRUE(system.apply(original));
    EXPECT_TRUE(theme.files.empty()); // no theme file of anyone's: the colors, through ours
    ASSERT_EQ(theme.applied.size(), 1u);
    EXPECT_EQ(theme.applied[0], (rmw::ports::ThemeLook{false, false, 0xC4D2691E}));
    EXPECT_TRUE(theme.named.empty());

    // What v1.7-v1.8 wrote for such an original ("windows"): the colors only, no theme of Windows'.
    ASSERT_TRUE(system.apply({{"appsLight", true}, {"systemLight", true}, {"accent", "#0078D4"}, {"theme", "windows"}}));
    EXPECT_TRUE(theme.files.empty());
    EXPECT_TRUE(theme.named.empty());

    // The user's own theme file, deleted since: its look comes back, and its name (as they had it).
    const std::string deleted = R"(C:\Users\me\Pictures\Gone.theme)";
    shell.gone.insert(deleted);
    ASSERT_TRUE(system.apply({{"appsLight", false}, {"systemLight", false}, {"theme", deleted}}));
    EXPECT_TRUE(theme.files.empty()); // never applied (it is gone), never replaced by Windows' own
    EXPECT_EQ(theme.applied.back().appsLight, false);
    ASSERT_EQ(theme.named.size(), 1u);
    EXPECT_EQ(theme.named[0], deleted);
    EXPECT_EQ(system.capture()->state["theme"], deleted);
    EXPECT_EQ(theme.forgotten, 1); // and ours goes from Settings' list
}

// Keeps every file a snapshot asks for, as the content store does.
class CopyingAssets final : public rmw::engine::IAssetSink
{
public:
    rmw::Result<std::filesystem::path> fromPackage(std::string_view) override
    {
        return rmw::fail(rmw::ErrorCode::Unsupported, "no package");
    }
    rmw::Result<std::vector<std::byte>> readPackageFile(std::string_view, std::uint64_t) override
    {
        return rmw::fail(rmw::ErrorCode::Unsupported, "no package");
    }
    rmw::Result<std::vector<std::string>> listPackageFolder(std::string_view) override
    {
        return rmw::fail(rmw::ErrorCode::Unsupported, "no package");
    }
    rmw::Result<std::filesystem::path> fromBytes(std::span<const std::byte>, std::string_view) override
    {
        return rmw::fail(rmw::ErrorCode::Unsupported, "no bytes");
    }
    rmw::Result<std::filesystem::path> fromSystem(const std::filesystem::path& file, std::string_view extension) override
    {
        kept.push_back(file);
        if (missing)
        {
            return rmw::fail(rmw::ErrorCode::NotFound, "gone (fake)");
        }
        return std::filesystem::path(LR"(C:\store\0123abcd.)" + std::wstring(extension.begin(), extension.end()));
    }

    std::vector<std::filesystem::path> kept;
    bool missing = false;
};

// The owner: "it does not save your Windows before". The snapshot kept only the theme's path, and Windows
// rewrites Custom.theme with every look (the rice's too): a restore re-applied the rice. Now it keeps the
// file itself.
TEST(Appearance, ASnapshotKeepsACopyOfTheUsersThemeFile)
{
    const AppearanceLogic logic;
    const std::string custom = R"(C:\Users\me\AppData\Local\Microsoft\Windows\Themes\Custom.theme)";
    CopyingAssets assets;
    Json state = {{"appsLight", false}, {"theme", custom}};
    ASSERT_TRUE(logic.internalize(state, assets));
    ASSERT_TRUE(state["theme"].is_object());
    EXPECT_EQ(state["theme"]["path"], custom);
    EXPECT_EQ(state["theme"]["copy"], R"(C:\store\0123abcd.theme)");
    ASSERT_EQ(assets.kept.size(), 1u);
    EXPECT_TRUE(logic.fieldEquivalent("theme", state["theme"], custom)); // the same file, copy or not
    EXPECT_FALSE(logic.fieldEquivalent("theme", state["theme"], R"(C:\Users\me\other.theme)"));
    EXPECT_FALSE(logic.fieldEquivalent("theme", state["theme"], "ricing-manager"));

    // Windows' own themes and ours are never copied; a file that cannot be read keeps its path.
    for (const std::string other : {std::string(R"(C:\WINDOWS\resources\Themes\aero.theme)"),
                                    std::string(R"(%SystemRoot%\resources\Themes\dark.theme)"),
                                    std::string(R"(C:\Users\me\AppData\Local\Microsoft\Windows\Themes\RicingManager.theme)"),
                                    std::string("ricing-manager"), std::string("windows")})
    {
        Json windows = {{"theme", other}};
        ASSERT_TRUE(logic.internalize(windows, assets));
        EXPECT_EQ(windows["theme"], other);
    }
    EXPECT_EQ(assets.kept.size(), 1u);
    assets.missing = true;
    Json gone = {{"theme", custom}};
    ASSERT_TRUE(logic.internalize(gone, assets));
    EXPECT_EQ(gone["theme"], custom);
}

TEST(Appearance, ARestorePutsTheUsersThemeFileBackFromItsCopy)
{
    FakeRegistry registry;
    FakeShell shell;
    FakeThemeApi theme(registry);
    const std::string custom = R"(C:\Users\me\AppData\Local\Microsoft\Windows\Themes\Custom.theme)";
    const std::string copy = R"(C:\store\0123abcd.theme)";
    // While the rice was on, Windows rewrote Custom.theme with the rice's look.
    theme.contents[custom] = "[the rice's look]";
    theme.looks[custom] = rmw::ports::ThemeLook{true, true, 0xC47AA2F7};
    theme.contents[copy] = "[my look]";
    theme.copyLooks[copy] = rmw::ports::ThemeLook{false, false, 0xC4123456};
    AppearanceSystem system(registry, shell, theme, std::chrono::milliseconds(0));

    const Json original = {{"appsLight", false},
                           {"systemLight", false},
                           {"accent", "#123456"},
                           {"theme", {{"path", custom}, {"copy", copy}}}};
    ASSERT_TRUE(system.apply(original));
    ASSERT_EQ(theme.putBack.size(), 2u); // before the theme is applied, and once more at the end
    EXPECT_EQ(theme.contents[custom], "[my look]"); // the file as it was, then applied
    ASSERT_EQ(theme.files.size(), 1u);
    EXPECT_EQ(theme.files[0], custom);
    EXPECT_TRUE(theme.applied.empty()); // their theme shows their look: nothing through ours
    EXPECT_EQ(registry.dword(kPersonalize, "AppsUseLightTheme"), 0u);
    EXPECT_EQ(registry.dword(kDwm, "ColorizationColor"), 0xC4123456u);
    EXPECT_EQ(system.capture()->state["theme"], custom);

    // A theme file the person deleted while the rice was on comes back as a file, and is applied.
    const std::string named = R"(C:\Users\me\Pictures\Meu tema.theme)";
    theme.contents.erase(named);
    shell.gone.insert(named);
    theme.onPutBack = [&](const std::string& file) { shell.gone.erase(file); };
    ASSERT_TRUE(system.apply({{"appsLight", false}, {"theme", {{"path", named}, {"copy", copy}}}}));
    EXPECT_EQ(theme.contents[named], "[my look]");
    EXPECT_EQ(theme.files.back(), named);
    EXPECT_EQ(system.capture()->state["theme"], named);

    // A copy that cannot be read: the theme is applied as it is (never Windows' defaults).
    ASSERT_TRUE(system.apply({{"appsLight", false}, {"theme", {{"path", custom}, {"copy", R"(C:\store\lost.theme)"}}}}));
    EXPECT_EQ(theme.files.back(), custom);
}

// Seen on a real Windows 11 (26300): switching the theme back, Windows saved the look it left (the
// rice's) into Custom.theme a moment after the file was put back. It is put back again at the end.
TEST(Appearance, ARestorePutsTheThemeFileBackAgainAfterWindowsRewritesIt)
{
    FakeRegistry registry;
    FakeShell shell;
    FakeThemeApi theme(registry);
    const std::string custom = R"(C:\Users\me\AppData\Local\Microsoft\Windows\Themes\Custom.theme)";
    const std::string copy = R"(C:\store\0123abcd.theme)";
    theme.contents[custom] = "[my look]";
    theme.contents[copy] = "[my look]";
    theme.looks[custom] = rmw::ports::ThemeLook{false, false, 0xC4123456};
    theme.onThemeFile = [&](const std::string& file) { theme.contents[file] = "[the rice's look]"; };
    AppearanceSystem system(registry, shell, theme, std::chrono::milliseconds(0));

    ASSERT_TRUE(system.apply({{"appsLight", false},
                              {"systemLight", false},
                              {"accent", "#123456"},
                              {"theme", {{"path", custom}, {"copy", copy}}}}));
    EXPECT_EQ(theme.contents[custom], "[my look]");
    EXPECT_EQ(theme.putBack.size(), 2u); // before the theme is applied, and after
    EXPECT_EQ(system.capture()->state["theme"], custom);
}

TEST(Appearance, AccentComparisonIgnoresCase)
{
    const AppearanceLogic logic;
    EXPECT_TRUE(logic.fieldEquivalent("accent", "#7aa2f7", "#7AA2F7"));
    EXPECT_FALSE(logic.fieldEquivalent("accent", "#7aa2f7", "#7AA2F8"));
    EXPECT_FALSE(logic.fieldEquivalent("appsLight", true, false));
}

// ---- taskbar ------------------------------------------------------------------------------------

TEST(Taskbar, RiceBecomesRegistryValues)
{
    rmw::domain::Rice rice;
    rice.taskbar = rmw::domain::TaskbarConfig{rmw::domain::TaskbarAlignment::Left, true, false,
                                              rmw::domain::TaskbarSearch::Hidden};
    NoAssets assets;
    EXPECT_EQ(TaskbarLogic().desiredFromRice(rice, assets).value(),
              (Json{{"alignment", 0}, {"autohide", true}, {"taskView", 0}, {"search", 0}}));
}

TEST(Taskbar, ABarThatReplacesItFreesItsSpace)
{
    rmw::domain::Rice rice;
    rice.bars.emplace_back().hideNativeTaskbar = true;
    NoAssets assets;
    EXPECT_EQ(TaskbarLogic().desiredFromRice(rice, assets).value(), (Json{{"autohide", true}}));

    // The bar wins over an explicit "no auto-hide": the space is needed.
    rice.taskbar = rmw::domain::TaskbarConfig{};
    rice.taskbar->autohide = false;
    EXPECT_EQ(TaskbarLogic().desiredFromRice(rice, assets).value(), (Json{{"autohide", true}}));

    // A style that replaces it does the same (M10: its own keys say nothing about it).
    rmw::domain::Rice styled;
    styled.bars.emplace_back().style = rmw::domain::BarStyle::Dock;
    EXPECT_EQ(TaskbarLogic().desiredFromRice(styled, assets).value(), (Json{{"autohide", true}}));
}

TEST(Taskbar, WindowsOwnStartTakesTheRicesChoices)
{
    rmw::domain::Rice rice;
    rice.start = rmw::domain::StartConfig{};
    rice.start->layout = rmw::domain::StartLayout::MoreRecommendations;
    rice.start->recommendations = false;
    NoAssets assets;
    EXPECT_EQ(TaskbarLogic().desiredFromRice(rice, assets).value(),
              (Json{{"startLayout", 2}, {"startRecentFiles", 0}, {"startTips", 0}}));
    // Our own menu alone changes nothing of Windows'.
    rice.start = rmw::domain::StartConfig{};
    rice.start->menu = rmw::domain::StartMenuKind::Ours;
    EXPECT_TRUE(TaskbarLogic().desiredFromRice(rice, assets)->empty());
}

TEST(Taskbar, AbsentValuesAreCapturedAsNullAndRestoredByDeleting)
{
    FakeRegistry registry;
    registry.setDword(kAdvanced, "TaskbarAl", 1);
    FakeShell shell;
    TaskbarSystem system(registry, shell);

    const auto before = system.capture();
    ASSERT_TRUE(before.has_value());
    EXPECT_EQ(before->state, (Json{{"alignment", 1},
                                   {"taskView", nullptr},
                                   {"search", nullptr},
                                   {"startLayout", nullptr},
                                   {"startRecentFiles", nullptr},
                                   {"startTips", nullptr},
                                   {"autohide", false}}));

    ASSERT_TRUE(system.apply({{"taskView", 0}, {"search", 3}, {"autohide", true}}));
    EXPECT_EQ(registry.dword(kAdvanced, "ShowTaskViewButton"), 0u);
    EXPECT_EQ(registry.dword(kSearch, "SearchboxTaskbarMode"), 3u);
    EXPECT_TRUE(shell.autohide);
    EXPECT_EQ(shell.broadcasts, (std::vector<std::string>{"TraySettings"}));

    ASSERT_TRUE(system.apply({{"taskView", nullptr}}));
    EXPECT_FALSE(registry.dword(kAdvanced, "ShowTaskViewButton").has_value());
    EXPECT_FALSE(system.apply({{"search", "box"}}).has_value());
    EXPECT_FALSE(system.apply({{"autohide", 1}}).has_value());
}

// ---- both modules under the real engine -------------------------------------------------------

TEST(ModulesContract, ApplyThenRestoreOriginalLeavesTheRegistryAsItWas)
{
    const rmw::test::TempDir dir;
    FakeRegistry registry;
    registry.setDword(kPersonalize, "AppsUseLightTheme", 1);
    registry.setDword(kAdvanced, "TaskbarAl", 1);
    FakeShell shell;
    FakeThemeApi theme(registry);
    const auto original = registry.values;

    const AppearanceLogic appearanceLogic;
    AppearanceSystem appearanceSystem(registry, shell, theme);
    const TaskbarLogic taskbarLogic;
    TaskbarSystem taskbarSystem(registry, shell);
    rmw::engine::ModuleCatalog catalog;
    ASSERT_TRUE(catalog.add(appearanceLogic));
    ASSERT_TRUE(catalog.add(taskbarLogic));
    ASSERT_TRUE(catalog.finalize());
    rmw::engine::LocalModuleRunner runner;
    runner.add(appearanceSystem);
    runner.add(taskbarSystem);

    auto state =
        rmw::engine::StateDb::open(dir.path() / "state.db", {.synchronous = rmw::storage::Synchronous::Off});
    ASSERT_TRUE(state.has_value());
    rmw::engine::ContentStore store(dir.path() / "store");
    rmw::engine::RiceEngine engine(*state, store, catalog, runner);

    rmw::domain::Rice rice;
    rice.meta.name = "Contract";
    rice.appearance = rmw::domain::AppearanceConfig{};
    rice.appearance->mode = rmw::domain::ThemeMode::Dark;
    rice.appearance->accent = rmw::domain::Color{0x7a, 0xa2, 0xf7, 0xff};
    rice.taskbar = rmw::domain::TaskbarConfig{rmw::domain::TaskbarAlignment::Left, std::nullopt, false,
                                              rmw::domain::TaskbarSearch::Icon};
    const auto applied = engine.apply(rice, dir.path());
    ASSERT_TRUE(applied.has_value()) << applied.error().toString();
    EXPECT_EQ(registry.dword(kPersonalize, "AppsUseLightTheme"), 0u);
    EXPECT_EQ(registry.dword(kAdvanced, "TaskbarAl"), 0u);
    EXPECT_EQ(registry.dword(kSearch, "SearchboxTaskbarMode"), 1u);

    const auto restored = engine.restoreOriginal();
    ASSERT_TRUE(restored.has_value()) << restored.error().toString();
    EXPECT_TRUE(restored->skipped.empty());
    // The theme rewrote SystemUsesLightTheme/ColorizationColor that did not exist before; the
    // restore puts their values back (Windows defaults), the rest is exactly the original.
    EXPECT_EQ(registry.dword(kPersonalize, "AppsUseLightTheme"), 1u);
    EXPECT_EQ(registry.dword(kAdvanced, "TaskbarAl"), 1u);
    EXPECT_FALSE(registry.dword(kAdvanced, "ShowTaskViewButton").has_value());
    EXPECT_FALSE(registry.dword(kSearch, "SearchboxTaskbarMode").has_value());
    EXPECT_EQ(registry.dword(kDwm, "ColorizationColor"), 0xC40078D4u);
    for (const auto& [key, value] : original)
    {
        EXPECT_EQ(registry.values.at(key), value) << key.first << "\\" << key.second;
    }
}

} // namespace
