// The screens that are made into code when rmw-bar is built (apps/bar/src/BuiltUi.hpp): spoken to by name,
// they answer as what Slint's interpreter makes of the same sources, and a bar of ours looks the same made
// either way.

#include "BuiltUi.hpp"
#include "EmbeddedUi.hpp"
#include "Headless.hpp"
#include "WidgetKinds.hpp"

#include "rmw/bar/Geometry.hpp"
#include "rmw/bar/Source.hpp"

#include <gtest/gtest.h>
#include <slint-interpreter.h>
#include <slint-platform.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace
{

using rmw::barapp::makeUi;
using rmw::barapp::Ui;
using slint::interpreter::Struct;
using slint::interpreter::Value;
using Rows = std::shared_ptr<slint::Model<Value>>;

Value text(std::string_view words)
{
    return Value(slint::SharedString(words));
}
Rows rowsOf(std::vector<Value> rows)
{
    return std::make_shared<slint::VectorModel<Value>>(std::move(rows));
}
slint::Image square(int side, std::uint32_t color)
{
    slint::SharedPixelBuffer<slint::Rgb8Pixel> pixels(static_cast<std::uint32_t>(side),
                                                      static_cast<std::uint32_t>(side));
    std::ranges::fill(std::span(pixels.begin(), pixels.end()),
                      slint::Rgb8Pixel{static_cast<std::uint8_t>(color >> 16U),
                                       static_cast<std::uint8_t>(color >> 8U),
                                       static_cast<std::uint8_t>(color)});
    return slint::Image(pixels);
}

TEST(BuiltUi, EveryScreenIsThereAndSaysWhatItLacks)
{
    rmw::test::ensureHeadless();
    for (const char* name : {"desk", "island", "popup", "tip", "prompt", "start", "customize", "tray-panel",
                             "icon", "control", "calendar"})
    {
        EXPECT_NE(makeUi(name), nullptr) << name;
    }
    EXPECT_EQ(makeUi("nothing"), nullptr);
    const Ui prompt = makeUi("prompt");
    EXPECT_TRUE(prompt->set_property("value-1", text("Recife")));
    EXPECT_EQ(std::string_view(*prompt->get_property("value-1")->to_string()), "Recife");
    EXPECT_FALSE(prompt->set_property("nobody", text("x")));
    EXPECT_TRUE(prompt->has("heading") && prompt->has("want-width") && !prompt->has("nobody"));
    EXPECT_FALSE(prompt->set_property("want-width", Value(3.0))) << "it is only read";
    EXPECT_GT(prompt->get_property("want-width")->to_number().value_or(0.0), 100.0);
    EXPECT_FALSE(prompt->get_property("nobody").has_value());
    EXPECT_TRUE(prompt->invoke("start"));
    EXPECT_FALSE(prompt->invoke("nothing"));
    EXPECT_FALSE(prompt->set_callback("nothing", [](std::span<const Value>) { return Value(); }));
}

TEST(BuiltUi, ACardIsAsHighAsItsWordsBeforeItHasASize)
{
    rmw::test::ensureHeadless();
    const Ui card = makeUi("notice");
    card->set_property("heading", text("Version 3.3.1 is ready"));
    card->set_property(
        "words", text("It goes in by itself when you are away for a while, or now: it takes a moment."));
    card->set_property("does", text("Update now"));
    card->set_property("later", text("Later"));
    const auto height = [&card] { return card->get_property("want-height")->to_number().value_or(0.0); };
    const double before = height();
    EXPECT_GT(before, 100.0);
    EXPECT_LT(before, 200.0) << "two lines of words, not one for each letter";
    card->show();
    rmw::test::HeadlessPlatform::last->resize(384, static_cast<std::uint32_t>(std::lround(before)));
    static_cast<void>(rmw::test::HeadlessPlatform::last->picture());
    EXPECT_NEAR(height(), before, 1.0);
    card->hide();
}

TEST(BuiltUi, AListGoesOnWithWhatChangesInIt)
{
    rmw::test::ensureHeadless();
    const Ui menu = makeUi("popup");
    const auto row = [](const char* name) {
        return Value(Struct{{"id", text(name)}, {"label", text(name)}, {"icon", text("")}});
    };
    auto rows = std::make_shared<slint::VectorModel<Value>>(std::vector<Value>{row("one")});
    EXPECT_FALSE(menu->set_rows("tint", rows)) << "it is no list";
    ASSERT_TRUE(menu->set_rows("items", rows));
    menu->show();
    auto* const window = rmw::test::HeadlessPlatform::last;
    window->resize(300, 300);
    static_cast<void>(window->picture());
    const double one = menu->get_property("want-height")->to_number().value_or(0.0);
    rows->push_back(row("two"));
    static_cast<void>(window->picture());
    EXPECT_GT(menu->get_property("want-height")->to_number().value_or(0.0), one + 10.0);
    menu->hide();
}

// What the wheel does: it takes a moment, as on the screen.
void scroll(rmw::test::HeadlessWindow* window, slint::LogicalPosition at, float by)
{
    window->window().dispatch_pointer_scroll_event(at, 0.0F, by);
    for (int i = 0; i < 40; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        slint::platform::update_timers_and_animations();
    }
    static_cast<void>(window->picture());
}

// (3.3.0: with more than eight tasks the newest ones were nowhere.)
TEST(BuiltUi, AListOfTheDesktopHasAllOfItsRows)
{
    rmw::test::ensureHeadless();
    for (const char* kind : {"tasks", "habits"})
    {
        const Ui card = makeUi("desk");
        card->set_property("kind", text(kind));
        card->set_property("size", Value(2.0));
        auto rows = std::make_shared<slint::VectorModel<Value>>();
        for (int i = 0; i < 30; ++i)
        {
            const std::string name = "Row " + std::to_string(i);
            const Value week(rowsOf(std::vector<Value>(7, Value(false))));
            rows->push_back(
                std::string_view(kind) == "tasks"
                    ? Value(Struct{{"text", text(name)}, {"done", Value(false)}})
                    : Value(Struct{{"name", text(name)}, {"done", Value(false)}, {"week", week}}));
        }
        ASSERT_TRUE(card->set_rows(kind, rows));
        card->set_property("now", Value(6.0));
        int pressed = -1;
        card->set_callback("toggle", [&pressed](std::span<const Value> arguments) {
            pressed = static_cast<int>(arguments[0].to_number().value_or(-1.0));
            return Value();
        });
        card->show();
        auto* const window = rmw::test::HeadlessPlatform::last;
        window->resize(328, 328);
        static_cast<void>(window->picture());
        // The last row in sight: a task, or today's heart of a habit.
        const bool tasks = std::string_view(kind) == "tasks";
        const slint::LogicalPosition low({tasks ? 120.0F : 300.0F, 306.0F});
        const auto press = [&] {
            pressed = -1;
            window->window().dispatch_pointer_move_event(low);
            window->window().dispatch_pointer_press_event(low, slint::PointerEventButton::Left);
            window->window().dispatch_pointer_release_event(low, slint::PointerEventButton::Left);
            return tasks ? pressed : pressed / 10;
        };
        const int first = press();
        EXPECT_GE(first, 7) << kind;
        EXPECT_LT(first, 10) << kind;
        scroll(window, low, -120.0F);
        EXPECT_GT(press(), first) << kind << ": the wheel moves it";
        scroll(window, low, -5'000.0F);
        EXPECT_EQ(press(), 29) << kind << ": to its last row";
        // One that was just written is brought into view from wherever one is.
        scroll(window, low, 5'000.0F);
        EXPECT_EQ(press(), first) << kind;
        rows->push_back(*rows->row_data(0));
        card->set_property("newest", Value(30.0));
        card->set_property("newest-turn", Value(1.0));
        for (int i = 0; i < 8; ++i)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(18));
            slint::platform::update_timers_and_animations();
            static_cast<void>(window->picture());
        }
        EXPECT_EQ(press(), 30) << kind;
        card->hide();
    }
}

TEST(BuiltUi, AMenuLongerThanItsPlaceScrolls)
{
    rmw::test::ensureHeadless();
    const Ui menu = makeUi("popup");
    auto rows = std::make_shared<slint::VectorModel<Value>>();
    for (int i = 0; i < 24; ++i)
    {
        rows->push_back(Value(Struct{{"id", text("row" + std::to_string(i))}, {"label", text("Row")}}));
    }
    ASSERT_TRUE(menu->set_rows("items", rows));
    std::string chosen;
    menu->set_callback("choose", [&chosen](std::span<const Value> arguments) {
        chosen = std::string(*arguments[0].to_string());
        return Value();
    });
    menu->show();
    auto* const window = rmw::test::HeadlessPlatform::last;
    window->resize(220, 300);
    static_cast<void>(window->picture());
    EXPECT_GT(menu->get_property("want-height")->to_number().value_or(0.0), 800.0);
    const slint::LogicalPosition low({100.0F, 290.0F});
    const auto press = [&] {
        window->window().dispatch_pointer_move_event(low);
        window->window().dispatch_pointer_press_event(low, slint::PointerEventButton::Left);
        window->window().dispatch_pointer_release_event(low, slint::PointerEventButton::Left);
    };
    scroll(window, low, -5'000.0F);
    press();
    EXPECT_EQ(chosen, "row23") << "its last row can be reached";
    // Opened again it begins at its first one.
    EXPECT_TRUE(menu->invoke("top"));
    static_cast<void>(window->picture());
    press();
    EXPECT_EQ(chosen, "row8") << "six pixels, and 34 for each row";
    menu->hide();
}

// The same widgets with the same to show, on a bar made each way.
struct Pair
{
    rmw::domain::BarConfig config;
    rmw::bar::GeneratedBar generated;
    Ui interpreted;
    Ui built;
    rmw::test::HeadlessWindow* windows[2] = {};
};

rmw::domain::BarConfig barOf(rmw::domain::BarPosition position, std::vector<std::string> left,
                             std::vector<std::string> center, std::vector<std::string> right)
{
    rmw::domain::BarConfig bar;
    bar.position = position;
    bar.thickness = 48;
    const auto fill = [](std::vector<rmw::domain::BarItem>& zone, std::vector<std::string>& ids) {
        for (std::string& id : ids)
        {
            rmw::domain::BarItem item;
            item.id = std::move(id);
            zone.push_back(std::move(item));
        }
    };
    fill(bar.left, left);
    fill(bar.center, center);
    fill(bar.right, right);
    return bar;
}

void feed(const Ui& bar, const rmw::bar::GeneratedBar& generated)
{
    const auto color = [](std::uint8_t r, std::uint8_t g, std::uint8_t b) {
        return Value(slint::Brush(slint::Color::from_rgb_uint8(r, g, b)));
    };
    bar->set_property("bar-background", color(32, 32, 40));
    bar->set_property("bar-foreground", color(240, 240, 240));
    bar->set_property("bar-accent", color(124, 108, 240));
    bar->set_property("bar-on", color(255, 255, 255));
    bar->set_property("bar-radius", Value(12.0));
    for (const auto& slot : generated.slots)
    {
        const auto say = [&](const char* name, const Value& value) {
            EXPECT_TRUE(bar->set_property(slot.prefix + "-" + name, value)) << slot.item->id << " " << name;
        };
        const auto list = [&](const char* name, const Rows& rows) {
            EXPECT_TRUE(bar->set_rows(slot.prefix + "-" + name, rows)) << slot.item->id << " " << name;
        };
        const std::string& id = slot.item->id;
        if (id == "clock")
        {
            say("text", text("21:48"));
            say("date", text("31/12/2026"));
            list("parts", rowsOf({text("21"), text("48")}));
        }
        else if (id == "start")
        {
            say("icon", text("tiles"));
        }
        else if (id == "dock" || id == "windows")
        {
            std::vector<Value> apps;
            for (int i = 0; i < 4; ++i)
            {
                Struct app{
                    {"id", Value(i)},
                    {"name", text(i == 1 ? "Browser" : "An app")},
                    {"line", text(i == 2 ? "files" : "")},
                    {"icon", Value(square(28, 0x3080FFU + (static_cast<std::uint32_t>(i) * 0x281000U)))},
                    {"mask", Value(false)},
                    {"active", Value(i == 1)},
                    {"attention", Value(false)}};
                if (id == "dock")
                {
                    app.set_field("running", Value(i < 2));
                    app.set_field("count", Value(1));
                }
                apps.emplace_back(app);
            }
            list(id == "dock" ? "apps" : "windows", rowsOf(std::move(apps)));
            say("current", Value(1));
            say("labels", Value(true));
            say("filled", Value(false));
        }
        else if (id == "tray")
        {
            list("icons", rowsOf({Value(Struct{{"id", Value(1)},
                                               {"icon", Value(square(16, 0x30C080U))},
                                               {"shape", Value(slint::Image())},
                                               {"rest", Value(slint::Image())},
                                               {"mixed", Value(false)},
                                               {"tone", Value(0)},
                                               {"name", text("An app")}})}));
            say("hidden-count", Value(2));
            say("expanded", Value(false));
            say("arrow", text("up"));
        }
        else if (id == "volume" || id == "battery" || id == "cpu")
        {
            say("line", text(id));
            say("text", text("82%"));
            say("show-text", Value(id == "cpu"));
            say("shown", Value(id != "battery"));
            say("level", Value(0.8));
            say("charging", Value(false));
        }
        else if (id == "media")
        {
            say("title", text("A song with a name that does not fit"));
            say("cover", Value(square(24, 0xA04060U)));
            say("has-cover", Value(true));
            say("progress", Value(0.4));
            say("playing", Value(true));
            say("shown", Value(true));
        }
        else if (id == "desktops")
        {
            list("desktops", rowsOf({Value(Struct{{"index", Value(1)}, {"active", Value(true)}}),
                                     Value(Struct{{"index", Value(2)}, {"active", Value(false)}})}));
        }
    }
}

TEST(BuiltUi, ABarOfOursIsTheSameMadeEitherWay)
{
    rmw::test::ensureHeadless();
    using Position = rmw::domain::BarPosition;
    std::vector<rmw::domain::BarConfig> bars = {
        barOf(Position::Bottom, {}, {"start", "windows", "tray"}, {"volume", "battery", "clock"}),
        barOf(Position::Bottom, {}, {"start", "dock", "separator", "tray", "volume", "clock"}, {}),
        barOf(Position::Top, {"start", "desktops", "windows"}, {"clock"},
              {"media", "cpu", "volume", "notifications"}),
        barOf(Position::Top, {"start", "media"}, {}, {"volume", "spacer", "clock"}),
        barOf(Position::Left, {"start", "dock"}, {"desktops"}, {"tray", "volume", "clock"}),
        barOf(Position::Right, {}, {"start", "windows", "clock"}, {}),
    };
    std::vector<Pair> pairs;
    pairs.reserve(bars.size());
    for (auto& bar : bars)
    {
        Pair& pair = pairs.emplace_back();
        pair.config = std::move(bar);
        pair.generated = rmw::bar::generateBarSource(pair.config, rmw::barapp::builtinKinds(),
                                                     rmw::barapp::builtinSources());
        pair.generated.source = rmw::bar::onlyUsed(pair.generated.source);
        slint::interpreter::ComponentCompiler compiler;
        const auto definition = compiler.build_from_source(pair.generated.source, "bar.slint");
        ASSERT_TRUE(definition.has_value()) << std::string_view(compiler.diagnostics()[0].message);
        pair.interpreted = rmw::barapp::interpretedUi(definition->create());
        pair.windows[0] = rmw::test::HeadlessPlatform::last;
        pair.built = rmw::barapp::makeBarUi(pair.config, pair.generated.slots);
        pair.windows[1] = rmw::test::HeadlessPlatform::last;
        const bool flat = rmw::bar::isHorizontal(pair.config.position);
        for (std::size_t i = 0; i < 2; ++i)
        {
            const Ui& ui = i == 0 ? pair.interpreted : pair.built;
            feed(ui, pair.generated);
            ui->show();
            pair.windows[i]->resize(flat ? 900U : 48U, flat ? 48U : 700U);
            static_cast<void>(pair.windows[i]->picture());
        }
    }
    for (int i = 0; i < 30; ++i) // what grows in gets there
    {
        slint::platform::update_timers_and_animations();
        for (const Pair& pair : pairs)
        {
            static_cast<void>(pair.windows[0]->picture());
            static_cast<void>(pair.windows[1]->picture());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    for (std::size_t n = 0; n < pairs.size(); ++n)
    {
        const Pair& pair = pairs[n];
        const auto one = pair.windows[0]->picture();
        const auto two = pair.windows[1]->picture();
        ASSERT_EQ(one.size(), two.size());
        std::size_t apart = 0;
        for (std::size_t i = 0; i < one.size(); ++i)
        {
            apart += std::max({std::abs(one[i].r - two[i].r), std::abs(one[i].g - two[i].g),
                               std::abs(one[i].b - two[i].b)}) > 8
                         ? 1U
                         : 0U;
        }
        EXPECT_EQ(apart, 0U) << "bar " << n;
        for (const char* name : {"bar-size", "bar-inset", "bar-thickness", "content-length"})
        {
            EXPECT_NEAR(pair.interpreted->get_property(name)->to_number().value_or(-1.0),
                        pair.built->get_property(name)->to_number().value_or(-2.0), 0.02)
                << "bar " << n << " " << name;
        }
        for (const auto& slot : pair.generated.slots)
        {
            for (const char* name : {"-at", "-long"})
            {
                EXPECT_NEAR(pair.interpreted->get_property(slot.prefix + name)->to_number().value_or(-1.0),
                            pair.built->get_property(slot.prefix + name)->to_number().value_or(-2.0), 0.02)
                    << "bar " << n << " " << slot.item->id << name;
            }
        }
    }
    // A click on each part of them says the same, with the same numbers.
    for (std::size_t n = 0; n < pairs.size(); ++n)
    {
        Pair& pair = pairs[n];
        std::string heard[2];
        for (std::size_t i = 0; i < 2; ++i)
        {
            const Ui& ui = i == 0 ? pair.interpreted : pair.built;
            for (const auto& slot : pair.generated.slots)
            {
                for (const std::string_view callback : slot.kind->callbacks)
                {
                    const std::string name =
                        slot.prefix + "-" + std::string(callback.substr(0, callback.find('(')));
                    EXPECT_TRUE(ui->set_callback(name, [&heard, i, name](std::span<const Value> arguments) {
                        heard[i] += name + "(";
                        for (const Value& argument : arguments)
                        {
                            const auto on = argument.to_bool();
                            heard[i] +=
                                on ? (*on ? "yes " : "no ")
                                   : std::to_string(std::lround(argument.to_number().value_or(-99.0))) + " ";
                        }
                        heard[i] += ") ";
                        return Value();
                    }));
                }
            }
            const bool flat = rmw::bar::isHorizontal(pair.config.position);
            auto& window = pair.windows[i]->window();
            for (float at = 4.0F; at < (flat ? 900.0F : 700.0F); at += 11.0F)
            {
                const slint::LogicalPosition place(flat ? slint::Point<float>{at, 24.0F}
                                                        : slint::Point<float>{24.0F, at});
                window.dispatch_pointer_move_event(place);
                for (const auto button : {slint::PointerEventButton::Left, slint::PointerEventButton::Right})
                {
                    window.dispatch_pointer_press_event(place, button);
                    window.dispatch_pointer_release_event(place, button);
                }
                window.dispatch_pointer_scroll_event(place, 0.0F, 30.0F);
            }
        }
        EXPECT_FALSE(heard[0].empty());
        EXPECT_EQ(heard[0], heard[1]) << "bar " << n;
        pair.interpreted->hide();
        pair.built->hide();
    }
    EXPECT_FALSE(pairs[0].built->set_property("w0-nobody", Value(1)));
    EXPECT_FALSE(pairs[0].built->set_rows("w0-icon", rowsOf({})));
}

// Many apps on a screen that is not that wide: they fold into one tile, and the clock and the tray stay where they
// are read. (They were pushed out at the end.)
TEST(BuiltUi, TheClockAndTheTrayStayHoweverManyAppsThereAre)
{
    rmw::test::ensureHeadless();
    using Position = rmw::domain::BarPosition;
    struct Crowd
    {
        rmw::domain::BarConfig bar;
        std::uint32_t length;
    };
    std::vector<Crowd> crowds;
    for (const std::uint32_t length : {720U, 911U, 1093U})
    {
        crowds.push_back({barOf(Position::Bottom, {}, {"start", "windows", "tray"}, {"volume", "clock"}), length});
        crowds.push_back({barOf(Position::Bottom, {}, {"start", "dock", "tray", "volume", "clock"}, {}), length});
        crowds.push_back({barOf(Position::Top, {"start", "windows"}, {"clock"}, {"tray", "volume"}), length});
        crowds.push_back({barOf(Position::Bottom, {"start"}, {"dock"}, {"tray", "volume", "clock"}), length});
    }
    crowds.push_back({barOf(Position::Left, {"start"}, {"dock"}, {"tray", "volume", "clock"}), 480U});
    crowds.push_back({barOf(Position::Right, {}, {"start", "windows", "tray"}, {"clock"}), 480U});
    for (std::size_t n = 0; n < crowds.size(); ++n)
    {
        const auto generated = rmw::bar::generateBarSource(crowds[n].bar, rmw::barapp::builtinKinds(),
                                                           rmw::barapp::builtinSources());
        const Ui bar = rmw::barapp::makeBarUi(crowds[n].bar, generated.slots);
        auto* const window = rmw::test::HeadlessPlatform::last;
        feed(bar, generated);
        bar->show();
        const bool flat = rmw::bar::isHorizontal(crowds[n].bar.position);
        const auto settled = [&](std::uint32_t length) {
            window->resize(flat ? length : 48U, flat ? 48U : length);
            for (int i = 0; i < 30; ++i)
            {
                slint::platform::update_timers_and_animations();
                static_cast<void>(window->picture());
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        };
        const auto number = [&](const std::string& name) {
            return bar->get_property(name)->to_number().value_or(-1.0);
        };
        settled(3000);
        std::vector<double> wanted;
        for (const auto& slot : generated.slots)
        {
            wanted.push_back(number(slot.prefix + "-long"));
        }
        std::string apps;
        double gap = 6.0;
        for (const auto& slot : generated.slots)
        {
            if (slot.item->id != "dock" && slot.item->id != "windows")
            {
                continue;
            }
            apps = slot.prefix;
            gap = slot.item->id == "dock" ? 6.0 : 4.0;
            std::vector<Value> rows;
            for (int i = 0; i < 40; ++i)
            {
                Struct app{{"id", Value(i)},
                           {"name", text("An app with a long name")},
                           {"line", text("files")},
                           {"icon", Value(slint::Image())},
                           {"mask", Value(false)},
                           {"active", Value(i == 30)},
                           {"attention", Value(false)}};
                if (slot.item->id == "dock")
                {
                    app.set_field("running", Value(true));
                    app.set_field("count", Value(1));
                }
                rows.emplace_back(app);
            }
            ASSERT_TRUE(bar->set_rows(slot.prefix + (slot.item->id == "dock" ? "-apps" : "-windows"),
                                      rowsOf(std::move(rows))));
            ASSERT_TRUE(bar->set_property(slot.prefix + "-current", Value(30)));
        }
        int more = -1;
        ASSERT_TRUE(bar->set_callback(apps + "-more", [&more](std::span<const Value> arguments) {
            more = static_cast<int>(arguments[0].to_number().value_or(-1.0));
            return Value();
        }));
        settled(crowds[n].length);
        double end = 0.0;
        for (std::size_t i = 0; i < generated.slots.size(); ++i)
        {
            const auto& slot = generated.slots[i];
            const double at = number(slot.prefix + "-at");
            const double width = number(slot.prefix + "-long");
            const std::string who = std::format("bar {} at {}: {}", n, crowds[n].length, slot.item->id);
            EXPECT_GE(at, end - 0.5) << who << " runs into the one before";
            EXPECT_LE(at + width, crowds[n].length + 0.5) << who << " is past the end";
            if (slot.prefix != apps)
            {
                EXPECT_NEAR(width, wanted[i], 1.0) << who << " is not whole";
            }
            end = at + width;
        }
        // The last of the apps' places says how many more there are, and opens them.
        const double tile = number("bar-size");
        const double step = tile + gap;
        const double room = number(apps + "-long");
        const int places = static_cast<int>((room - tile + 1.0) / step);
        EXPECT_GE(places, 1) << n;
        const auto along = static_cast<float>(number(apps + "-at") + (places * step) + (tile / 2));
        const slint::LogicalPosition place(flat ? slint::Point<float>{along, 24.0F}
                                                : slint::Point<float>{24.0F, along});
        window->window().dispatch_pointer_move_event(place);
        window->window().dispatch_pointer_press_event(place, slint::PointerEventButton::Left);
        window->window().dispatch_pointer_release_event(place, slint::PointerEventButton::Left);
        EXPECT_EQ(more, places) << "bar " << n;
        bar->hide();
    }
}

TEST(BuiltUi, OnlyWhatABarUsesIsCompiled)
{
    const auto bar = barOf(rmw::domain::BarPosition::Bottom, {}, {"clock"}, {});
    const std::string whole =
        rmw::bar::generateBarSource(bar, rmw::barapp::builtinKinds(), rmw::barapp::builtinSources()).source;
    const std::string used = rmw::bar::onlyUsed(whole);
    EXPECT_LT(used.size(), whole.size());
    EXPECT_NE(used.find("component RmwClock "), std::string::npos);
    EXPECT_EQ(used.find("component RmwDock "), std::string::npos);
    EXPECT_NE(used.find("global RmwIcons "), std::string::npos) << "the clock's own pieces come along";
    // A plugin's own, between ours and the bar, is never taken out.
    EXPECT_NE(rmw::bar::onlyUsed("component RmwGone {\n}\ncomponent Theirs { }\nexport component Bar { }\n")
                  .find("Theirs"),
              std::string::npos);
    // In one line, with a brace in a text, before a comment with one: nothing of what follows goes with it.
    constexpr std::string_view kTight = "struct RmwOne { a: int }\n"
                                        "component RmwTwo { Text { text: \"}\"; } /* } */ // }\n}\n"
                                        "struct Theirs {\n    id: int,\n}\ncomponent Widget { }\n";
    EXPECT_EQ(rmw::bar::onlyUsed(kTight), "struct Theirs {\n    id: int,\n}\ncomponent Widget { }\n");
    // A plugin's are named after it, with a dash: used, they stay.
    constexpr std::string_view kPlugin =
        "export struct Rmwp3-Item { id: int }\ncomponent Rmwp3-Tray {\n    in property "
        "<[Rmwp3-Item]> items;\n}\nexport component Bar {\n    w0 := Rmwp3-Tray { }\n}\n";
    EXPECT_EQ(rmw::bar::onlyUsed(kPlugin), kPlugin);
    EXPECT_EQ(rmw::bar::onlyUsed(""), "");
}

} // namespace
