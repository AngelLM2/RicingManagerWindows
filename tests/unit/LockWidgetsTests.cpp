// The widgets drawn into the lock screen's picture (ADR-0032): in the file, in the plan, where they go, and
// that the person's own picture always comes back.

#include "FakePorts.hpp"
#include "TempDir.hpp"

#include "rmw/bar/Lock.hpp"
#include "rmw/bar/Plan.hpp"
#include "rmw/domain/RiceParser.hpp"
#include "rmw/domain/RiceWriter.hpp"
#include "rmw/engine/RiceEngine.hpp"
#include "rmw/modules/LockScreen.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace
{

using namespace rmw::domain;
using rmw::bar::LockCanvas;
using rmw::bar::Rect;
using rmw::engine::Json;

std::optional<Rice> riceOf(const std::string& text)
{
    Diagnostics diagnostics;
    auto rice = parseRice("schema = 1\n[meta]\nname = \"Lock\"\n" + text, diagnostics);
    return rice ? std::optional(std::move(*rice)) : std::nullopt;
}

TEST(LockWidgets, GoThroughTheFile)
{
    const auto rice = riceOf("[lockscreen]\nwidgets = [\"weather\", \"moon\", \"moon\"]\nside = \"left\"\n");
    ASSERT_TRUE(rice.has_value());
    EXPECT_EQ(rice->lockscreen->widgets, (std::vector<std::string>{"weather", "moon"}));
    EXPECT_EQ(rice->lockscreen->side, LockSide::Left);
    EXPECT_TRUE(rice->lockscreen->setsPicture());
    Diagnostics diagnostics;
    const auto again = parseRice(writeRice(*rice), diagnostics);
    ASSERT_TRUE(again.has_value()) << writeRice(*rice);
    EXPECT_EQ(again->lockscreen->widgets, rice->lockscreen->widgets);
    EXPECT_EQ(again->lockscreen->side, LockSide::Left);

    // Each where it was put.
    const auto placed = riceOf("[lockscreen]\nwidgets = [\"weather\", \"moon\"]\nplaces = { moon = [0.25, "
                               "0.5], weather = [1, 0] }\n");
    ASSERT_TRUE(placed.has_value());
    ASSERT_EQ(placed->lockscreen->places.size(), 2U);
    const auto reread = parseRice(writeRice(*placed), diagnostics);
    ASSERT_TRUE(reread.has_value()) << writeRice(*placed);
    EXPECT_EQ(reread->lockscreen->places, placed->lockscreen->places);
    EXPECT_FALSE(riceOf("[lockscreen]\nwidgets = [\"moon\"]\nplaces = { moon = [2, 0.5] }\n").has_value());
    EXPECT_FALSE(riceOf("[lockscreen]\nwidgets = [\"moon\"]\nplaces = { clock = [0.1, 0.5] }\n").has_value());

    // Off unless it is asked for, and then on the right.
    EXPECT_TRUE(riceOf("[lockscreen]\ntips = false\n")->lockscreen->widgets.empty());
    EXPECT_FALSE(riceOf("[lockscreen]\ntips = false\n")->lockscreen->setsPicture());
    EXPECT_EQ(riceOf("[lockscreen]\nwidgets = [\"moon\"]\n")->lockscreen->side, LockSide::Right);

    // Windows draws the clock; what is private, or old in a minute, stays out.
    for (const char* kind : {"clock", "note", "tasks", "habits", "music", "system", "toaster"})
    {
        EXPECT_FALSE(riceOf(std::string("[lockscreen]\nwidgets = [\"") + kind + "\"]\n").has_value()) << kind;
    }
    EXPECT_FALSE(riceOf("[lockscreen]\nwidgets = [\"moon\"]\nspotlight = true\n").has_value());
    EXPECT_FALSE(riceOf("[lockscreen]\nwidgets = [\"moon\"]\nside = \"top\"\n").has_value());
}

TEST(LockWidgets, WearTheLookOfTheDesktops)
{
    const auto rice = riceOf("[palette]\nnight = \"#101020\"\naccent = \"#ff8800\"\n"
                             "[lockscreen]\nwidgets = [\"countdown\", \"photos\"]\n"
                             "[[widget]]\nkind = \"photos\"\nstyle = \"clear\"\n"
                             "[[widget]]\nkind = \"countdown\"\nstyle = \"metal\"\nface = \"ring\"\n"
                             "tint = \"palette.night\"\n");
    ASSERT_TRUE(rice.has_value());
    const auto lock = rmw::bar::lockFromRice(*rice);
    ASSERT_TRUE(lock.has_value());
    ASSERT_EQ(lock->widgets.size(), 2u);
    EXPECT_EQ(lock->widgets[0].style, DeskStyle::Metal);
    EXPECT_EQ(lock->widgets[0].size, DeskSize::Small);
    EXPECT_EQ(std::get<Color>(lock->widgets[0].tint->value).toHex(), "#101020");
    EXPECT_EQ(std::get<Color>(lock->widgets[0].accent->value).toHex(), "#FF8800");
    EXPECT_NE(lock->widgets[1].style, DeskStyle::Clear) << "a photo has its card there";
    EXPECT_FALSE(rmw::bar::lockFromRice(*riceOf("[lockscreen]\ntips = true\n")).has_value());

    rmw::bar::Plan plan;
    plan.lock = *lock;
    plan.lock->picture = std::filesystem::path(L"C:\\store\\a.jpg");
    plan.lock->side = LockSide::Left;
    plan.lock->source = "C:\\rices\\a";
    plan.lock->turn = 7;
    plan.lock->places = {{"photos", 0.2, 0.75}};
    EXPECT_FALSE(rmw::bar::isEmpty(plan)) << "somebody has to draw it";
    const auto read = rmw::bar::planFromJson(rmw::bar::toJson(plan));
    ASSERT_TRUE(read.has_value()) << read.error().toString();
    ASSERT_TRUE(read->lock.has_value());
    EXPECT_EQ(read->lock->widgets.size(), 2u);
    EXPECT_EQ(read->lock->picture, plan.lock->picture);
    EXPECT_EQ(read->lock->side, LockSide::Left);
    EXPECT_EQ(read->lock->source, plan.lock->source);
    EXPECT_EQ(read->lock->turn, 7);
    EXPECT_EQ(read->lock->places, plan.lock->places);
    // It is Windows': a rice's file saved, and not applied, leaves it.
    EXPECT_TRUE(rmw::bar::after(plan, {}, L"C:\\rices\\b").lock.has_value());

    plan.lock->widgets[0].kind = "note";
    EXPECT_FALSE(rmw::bar::planFromJson(rmw::bar::toJson(plan)).has_value());
    plan.lock->widgets[0].kind = "moon";
    plan.lock->picture = std::filesystem::path(L"a.jpg");
    EXPECT_FALSE(rmw::bar::planFromJson(rmw::bar::toJson(plan)).has_value());
}

bool touch(const Rect& a, const Rect& b)
{
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

TEST(LockPlace, NeverWhereWindowsDraws)
{
    const std::vector<DeskSize> all = {DeskSize::Medium, DeskSize::Medium, DeskSize::Small, DeskSize::Small,
                                       DeskSize::Medium};
    struct Monitor
    {
        std::int32_t width, height;
        double scale;
    };
    for (const Monitor& monitor :
         {Monitor{1920, 1080, 1.0}, Monitor{1920, 1080, 1.5}, Monitor{3840, 2160, 1.5}, // 16:9
          Monitor{1920, 1200, 1.25}, Monitor{2880, 1800, 2.0},                          // 16:10
          Monitor{2560, 1080, 1.0}, Monitor{3440, 1440, 1.0},                           // 21:9
          Monitor{1024, 768, 1.0}, Monitor{1600, 1200, 1.0},                            // 4:3
          Monitor{1080, 1920, 1.0}, Monitor{1440, 2560, 1.25}})                         // portrait
    {
        for (const bool windows11 : {true, false})
        {
            for (const LockSide side : {LockSide::Left, LockSide::Right})
            {
                const LockCanvas canvas{monitor.width, monitor.height, monitor.scale, windows11};
                const auto windows = rmw::bar::lockReserve(canvas);
                const auto layout = rmw::bar::lockPlaces(canvas, side, all);
                const std::string where = std::to_string(monitor.width) + "x" +
                                          std::to_string(monitor.height) + (windows11 ? " 11" : " 10") +
                                          (side == LockSide::Left ? " left" : " right");
                ASSERT_FALSE(layout.rects.empty()) << where;
                ASSERT_LE(layout.rects.size(), all.size()) << where;
                for (std::size_t i = 0; i < layout.rects.size(); ++i)
                {
                    const Rect& card = layout.rects[i];
                    EXPECT_FALSE(card.empty()) << where;
                    EXPECT_FALSE(touch(card, windows.clock)) << where << " " << i;
                    EXPECT_FALSE(touch(card, windows.strip)) << where << " " << i;
                    EXPECT_GE(card.left, 0) << where;
                    EXPECT_GE(card.top, 0) << where;
                    EXPECT_LE(card.right, monitor.width) << where;
                    EXPECT_LE(card.bottom, monitor.height) << where;
                    for (std::size_t j = 0; j < i; ++j)
                    {
                        EXPECT_FALSE(touch(card, layout.rects[j])) << where << " " << i << " " << j;
                    }
                }
            }
        }
    }
    // On an ordinary screen all of them fit, and two small ones share a line.
    const LockCanvas ordinary{1920, 1080, 1.0, true};
    const auto layout = rmw::bar::lockPlaces(ordinary, LockSide::Right, all);
    ASSERT_EQ(layout.rects.size(), all.size());
    EXPECT_EQ(layout.rects[2].top, layout.rects[3].top);
    EXPECT_GT(layout.rects[0].left, 960);
    EXPECT_LT(rmw::bar::lockPlaces(ordinary, LockSide::Left, all).rects[0].right, 960);
    // One alone is as large as they get.
    const std::vector<DeskSize> one = {DeskSize::Medium};
    EXPECT_NEAR(rmw::bar::lockPlaces(ordinary, LockSide::Right, one).scale, 1.4, 1e-9);
    EXPECT_TRUE(rmw::bar::lockPlaces({}, LockSide::Right, one).rects.empty());
    EXPECT_TRUE(rmw::bar::lockPlaces(ordinary, LockSide::Right, {}).rects.empty());
}

TEST(LockPlace, EachGoesWhereItIsPutAndNeverUnderTheClock)
{
    const LockCanvas ordinary{1920, 1080, 1.0, true};
    const auto windows = rmw::bar::lockReserve(ordinary);
    const std::vector<std::string> kinds = {"weather", "calendar", "moon"};
    const auto middle = [](const Rect& at) {
        return std::pair((at.left + at.right) / 2.0, (at.top + at.bottom) / 2.0);
    };
    // With none put by hand it is the column there was.
    const std::vector<DeskSize> sizes = {DeskSize::Medium, DeskSize::Medium, DeskSize::Small};
    EXPECT_EQ(rmw::bar::lockLayout(ordinary, LockSide::Right, kinds, {}).rects,
              rmw::bar::lockPlaces(ordinary, LockSide::Right, sizes).rects);
    // One on the other side; the others stay in their column.
    const std::vector<LockPlace> one = {{"weather", 0.2, 0.5}};
    const auto layout = rmw::bar::lockLayout(ordinary, LockSide::Right, kinds, one);
    ASSERT_EQ(layout.rects.size(), 3U);
    EXPECT_NEAR(middle(layout.rects[0]).first, 384.0, 1.0);
    EXPECT_NEAR(middle(layout.rects[0]).second, 540.0, 1.0);
    EXPECT_GT(layout.rects[1].left, 960);
    // On the clock, on the strip, out of the screen, all at one place: as near as there is room, none on
    // another.
    for (const auto& [x, y] :
         std::vector<std::pair<double, double>>{{0.5, 0.1}, {0.5, 0.99}, {0.0, 0.0}, {1.0, 1.0}, {0.5, 0.5}})
    {
        const std::vector<LockPlace> all = {{"weather", x, y}, {"calendar", x, y}, {"moon", x, y}};
        const auto put = rmw::bar::lockLayout(ordinary, LockSide::Left, kinds, all);
        for (std::size_t i = 0; i < put.rects.size(); ++i)
        {
            const Rect& card = put.rects[i];
            ASSERT_FALSE(card.empty());
            EXPECT_TRUE(card.left >= 0 && card.top >= 0 && card.right <= 1920 && card.bottom <= 1080);
            EXPECT_FALSE(touch(card, windows.clock)) << x << " " << y;
            EXPECT_FALSE(touch(card, windows.strip)) << x << " " << y;
            for (std::size_t j = 0; j < i; ++j)
            {
                EXPECT_FALSE(touch(card, put.rects[j])) << x << " " << y << ": " << i << " " << j;
            }
        }
        // Where they ended up is a place they stay at.
        std::vector<LockPlace> again;
        for (std::size_t i = 0; i < kinds.size(); ++i)
        {
            again.push_back(
                {kinds[i], middle(put.rects[i]).first / 1920.0, middle(put.rects[i]).second / 1080.0});
        }
        const auto same = rmw::bar::lockLayout(ordinary, LockSide::Left, kinds, again);
        for (std::size_t i = 0; i < kinds.size(); ++i)
        {
            EXPECT_NEAR(same.rects[i].left, put.rects[i].left, 1);
            EXPECT_NEAR(same.rects[i].top, put.rects[i].top, 1);
        }
    }
    // The first of two at one place has it.
    const auto first = rmw::bar::lockLayout(
        ordinary, LockSide::Right, kinds, std::vector<LockPlace>{{"moon", 0.2, 0.5}, {"weather", 0.2, 0.5}});
    EXPECT_NEAR(middle(first.rects[2]).first, 384.0, 1.0);
    EXPECT_NEAR(middle(first.rects[2]).second, 540.0, 1.0);
    EXPECT_TRUE(rmw::bar::lockLayout({}, LockSide::Left, kinds, one).rects.empty());
}

TEST(LockPlace, ACardIsLaidOverThePicture)
{
    std::vector<std::uint8_t> picture(4 * 2 * 3, 100);
    // Opaque red, half of black, nothing; hanging one pixel out of the left edge.
    const std::vector<std::uint32_t> card = {0xFF0000FFU, 0xFFFF0000U, 0x80000000U, 0x00000000U};
    rmw::bar::layOver(picture, 4, 2, card, 4, -1, 1);
    EXPECT_EQ(std::vector<std::uint8_t>(picture.begin(), picture.begin() + 12),
              std::vector<std::uint8_t>(12, 100));
    EXPECT_EQ(std::vector<std::uint8_t>(picture.begin() + 12, picture.begin() + 15),
              (std::vector<std::uint8_t>{0, 0, 255}));
    EXPECT_EQ(picture[15], 50);
    EXPECT_EQ(picture[18], 100);
    rmw::bar::layOver(picture, 400, 200, card, 4, 0, 0); // not that large: nothing is touched
    EXPECT_EQ(picture[18], 100);
}

// The engine with the real module over a fake Windows.
class LockWidgetsEngine : public ::testing::Test
{
protected:
    void SetUp() override
    {
        auto state = rmw::engine::StateDb::open(m_dir.path() / "state.db",
                                                {.synchronous = rmw::storage::Synchronous::Off});
        ASSERT_TRUE(state.has_value()) << state.error().toString();
        m_state.emplace(std::move(*state));
        m_store.emplace(m_dir.path() / "store");
        ASSERT_TRUE(m_catalog.add(m_logic));
        ASSERT_TRUE(m_catalog.finalize());
        m_runner.add(m_system);
        m_engine.emplace(*m_state, *m_store, m_catalog, m_runner);
        m_own = m_dir.path() / "own.jpg";
        std::ofstream(m_own, std::ios::binary) << "the person's";
        m_lockScreen.source = m_own.string();
        m_registry.values[{kDelivery, "RotatingLockScreenEnabled"}] = rmw::ports::RegistryValue::fromDword(0);
        m_rice.meta.name = "Lock";
        m_rice.lockscreen.emplace();
        m_rice.lockscreen->widgets = {"moon"};
    }

    // What the core does with a picture rmw-bar drew.
    std::string drawn(const std::string& content)
    {
        const auto stored = m_store->importBytes(std::as_bytes(std::span(content)), "jpg");
        EXPECT_TRUE(stored.has_value());
        const auto set = m_engine->applyFields(
            "lockscreen", Json{{"picture", {{"spotlight", false}, {"file", stored->string()}}}},
            "Lock screen widgets");
        EXPECT_TRUE(set.has_value()) << set.error().toString();
        return stored->string();
    }

    std::size_t stored() const
    {
        return static_cast<std::size_t>(
            std::distance(std::filesystem::directory_iterator(m_dir.path() / "store"), {}));
    }

    static constexpr const char* kDelivery =
        R"(Software\Microsoft\Windows\CurrentVersion\ContentDeliveryManager)";
    rmw::test::TempDir m_dir;
    rmw::test::FakeRegistry m_registry;
    rmw::test::FakeLockScreen m_lockScreen;
    rmw::modules::LockScreenLogic m_logic;
    rmw::modules::LockScreenSystem m_system{m_registry, m_lockScreen};
    rmw::engine::ModuleCatalog m_catalog;
    rmw::engine::LocalModuleRunner m_runner;
    std::optional<rmw::engine::StateDb> m_state;
    std::optional<rmw::engine::ContentStore> m_store;
    std::optional<rmw::engine::RiceEngine> m_engine;
    std::filesystem::path m_own;
    Rice m_rice;
};

TEST_F(LockWidgetsEngine, ThePersonsPictureComesBackAfterManyDrawings)
{
    ASSERT_TRUE(m_engine->apply(m_rice, m_dir.path()).has_value());
    EXPECT_EQ(m_lockScreen.source, m_own.string()) << "nothing is drawn yet: nothing changes";
    EXPECT_EQ(m_lockScreen.sets, 0);
    EXPECT_TRUE(m_state->applied("lockscreen")->contains("picture")) << "and it is ours from here on";

    drawn("monday");
    const std::size_t after = stored();
    const std::string last = drawn("tuesday");
    EXPECT_EQ(m_lockScreen.source, last);
    EXPECT_EQ(stored(), after) << "the drawing before it is not kept";
    // Ours, not a change the person made; and no entry of the history for each day.
    EXPECT_TRUE(m_engine->driftedFields("lockscreen")->empty());
    EXPECT_EQ(m_state->history()->size(), 1u);

    ASSERT_TRUE(m_engine->restoreOriginal().has_value());
    EXPECT_EQ(m_lockScreen.source, m_own.string());
    EXPECT_TRUE(m_state->applied("lockscreen")->empty());
}

TEST_F(LockWidgetsEngine, UndoingTheLookBringsThePictureBackToo)
{
    const auto applied = m_engine->apply(m_rice, m_dir.path());
    ASSERT_TRUE(applied.has_value());
    drawn("monday");
    ASSERT_TRUE(m_engine->restoreHistory(applied->historyId).has_value());
    EXPECT_EQ(m_lockScreen.source, m_own.string());
}

TEST_F(LockWidgetsEngine, AnAutomaticLookTakesThePictureToo)
{
    // (What Windows shows is as good as what it asks for, and still it becomes ours.)
    ASSERT_TRUE(m_engine->applyAutomatic(m_rice, m_dir.path(), "rule").has_value());
    EXPECT_TRUE(m_state->applied("lockscreen")->contains("picture"));
    drawn("monday");
    ASSERT_TRUE(m_engine->restoreOriginal().has_value());
    EXPECT_EQ(m_lockScreen.source, m_own.string());
}

TEST_F(LockWidgetsEngine, ThePersonsNewChoiceIsSeen)
{
    ASSERT_TRUE(m_engine->apply(m_rice, m_dir.path()).has_value());
    drawn("monday");
    m_lockScreen.source = R"(C:\Users\me\new.jpg)";
    EXPECT_EQ(*m_engine->driftedFields("lockscreen"), (std::vector<std::string>{"picture"}));
}

TEST_F(LockWidgetsEngine, SpotlightIsOnAgain)
{
    m_registry.values[{kDelivery, "RotatingLockScreenEnabled"}] = rmw::ports::RegistryValue::fromDword(1);
    ASSERT_TRUE(m_engine->apply(m_rice, m_dir.path()).has_value());
    EXPECT_EQ(m_registry.values.at({kDelivery, "RotatingLockScreenEnabled"}).dword, 1u);
    drawn("monday");
    EXPECT_EQ(m_registry.values.at({kDelivery, "RotatingLockScreenEnabled"}).dword, 0u);
    ASSERT_TRUE(m_engine->restoreOriginal().has_value());
    EXPECT_EQ(m_registry.values.at({kDelivery, "RotatingLockScreenEnabled"}).dword, 1u);
    EXPECT_EQ(m_lockScreen.source, m_own.string());
}

} // namespace
