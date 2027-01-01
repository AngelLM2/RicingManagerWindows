#include "AppLook.hpp"
#include "BarWindow.hpp"
#include "EmbeddedUi.hpp"
#include "Panel.hpp"
#include "PanelLook.hpp"
#include "PluginWidgets.hpp"
#include "ScreenWatch.hpp"
#include "StartMenu.hpp"
#include "Surface.hpp"
#include "Widgets.hpp"

#include "rmw/bar/Source.hpp"
#include "rmw/bar/WidgetSource.hpp"
#include "rmw/providers/System.hpp"

#include <gtest/gtest.h>
#include <slint-interpreter.h>
#include <slint-platform.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <regex>
#include <thread>

// The bar's drawing without windows: a platform whose windows are only a renderer and a size.
namespace
{

using rmw::barapp::Surface;
using slint::interpreter::Value;

class HeadlessWindow final : public slint::platform::WindowAdapter
{
public:
    slint::platform::AbstractRenderer& renderer() override { return m_renderer; }
    slint::PhysicalSize size() override { return m_size; }

    void resize(std::uint32_t width, std::uint32_t height)
    {
        m_size = slint::PhysicalSize({width, height});
        window().dispatch_scale_factor_change_event(1.0F);
        window().dispatch_resize_event(
            slint::LogicalSize({static_cast<float>(width), static_cast<float>(height)}));
    }

    void draw(Surface& surface, bool translucent, const Surface::Matte& matte)
    {
        surface.resize(m_size.width, m_size.height);
        surface.paint(
            [this](std::span<slint::Rgb8Pixel> buffer, std::size_t stride) {
                [[maybe_unused]] const auto region = m_renderer.render(buffer, stride);
            },
            translucent, matte);
    }

private:
    slint::platform::SoftwareRenderer m_renderer{
        slint::platform::SoftwareRenderer::RepaintBufferType::NewBuffer};
    slint::PhysicalSize m_size{slint::Size<std::uint32_t>{1, 1}};
};

class HeadlessPlatform final : public slint::platform::Platform
{
public:
    std::unique_ptr<slint::platform::WindowAdapter> create_window_adapter() override
    {
        auto window = std::make_unique<HeadlessWindow>();
        last = window.get();
        return window;
    }

    static inline HeadlessWindow* last = nullptr;
};

void ensurePlatform()
{
    static const bool once = [] {
        slint::platform::set_platform(std::make_unique<HeadlessPlatform>());
        return true;
    }();
    (void)once;
}

slint::ComponentHandle<slint::interpreter::ComponentInstance> compile(const std::string& source)
{
    ensurePlatform();
    slint::interpreter::ComponentCompiler compiler;
    const auto definition = compiler.build_from_source(source, "test.slint");
    std::string problems;
    for (const auto& diagnostic : compiler.diagnostics())
    {
        problems += std::format("{}:{} {}\n", diagnostic.line, diagnostic.column,
                                std::string_view(diagnostic.message));
    }
    EXPECT_TRUE(definition.has_value()) << problems << source;
    if (!definition)
    {
        std::abort(); // the tests below cannot go on
    }
    return definition->create();
}

// Lets what grows and unfolds get there.
void settle()
{
    for (int i = 0; i < 25; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        slint::platform::update_timers_and_animations();
    }
}

std::uint32_t alphaOf(std::uint32_t pixel)
{
    return pixel >> 24;
}

Surface::Matte matteOf(const slint::ComponentHandle<slint::interpreter::ComponentInstance>& instance,
                       const std::string& property = "bar-matte")
{
    return [instance, property](bool white) {
        const auto color =
            white ? slint::Color::from_rgb_uint8(255, 255, 255) : slint::Color::from_rgb_uint8(0, 0, 0);
        instance->set_property(property, Value(slint::Brush(color)));
    };
}

TEST(BarSurface, RecoversCoverageFromTwoPasses)
{
    auto instance = compile(R"(
export component Test inherits Window {
    in property <brush> bar-matte: #000000;
    background: root.bar-matte;
    Rectangle { x: 0px; y: 0px; width: 10px; height: 10px; background: #ff0000; }
    Rectangle { x: 10px; y: 0px; width: 10px; height: 10px; background: #0000ff80; }
}
)");
    HeadlessPlatform::last->resize(30, 10);
    Surface surface;
    HeadlessPlatform::last->draw(surface, true, matteOf(instance));
    const auto pixels = surface.pixels();
    const std::uint32_t opaque = pixels[5 * 30 + 5];
    const std::uint32_t half = pixels[5 * 30 + 15];
    const std::uint32_t empty = pixels[5 * 30 + 25];
    EXPECT_EQ(alphaOf(opaque), 255u);
    EXPECT_EQ((opaque >> 16) & 0xFF, 255u); // red
    EXPECT_NEAR(static_cast<int>(alphaOf(half)), 128, 2);
    EXPECT_NEAR(static_cast<int>(half & 0xFF), 128, 2); // blue, premultiplied
    EXPECT_EQ(alphaOf(empty), 0u);
    EXPECT_EQ(empty, 0u);

    // Opaque mode: one pass, everything alpha 255.
    HeadlessPlatform::last->draw(surface, false, matteOf(instance));
    EXPECT_EQ(alphaOf(surface.pixels()[5 * 30 + 25]), 255u);
}

TEST(BarSurface, WorkspacesLookLikeTheDesktops)
{
    rmw::domain::BarConfig config;
    config.left = {{"workspaces", {}}};
    const auto generated =
        rmw::bar::generateBarSource(config, rmw::barapp::builtinKinds(), rmw::barapp::builtinSources());
    EXPECT_TRUE(generated.unknown.empty());
    auto instance = compile(generated.source);
    // What the provider sets: workspace 1 (with windows) and 3 (shown).
    auto items = std::make_shared<slint::VectorModel<Value>>();
    for (const int i : {0, 2})
    {
        items->push_back(Value(
            slint::interpreter::Struct{{"index", Value(static_cast<double>(i))}, {"active", Value(i == 2)}}));
    }
    EXPECT_TRUE(instance->set_property("w0-desktops", Value(std::shared_ptr<slint::Model<Value>>(items))));
    EXPECT_TRUE(instance->set_callback("w0-select", [](std::span<const Value>) { return Value(); }));
}

TEST(BarSurface, GeneratedBarsCompileAndDraw)
{
    for (const auto position : {rmw::domain::BarPosition::Bottom, rmw::domain::BarPosition::Left})
    {
        rmw::domain::BarConfig config;
        config.position = position;
        config.left = {{"start", {}}, {"desktops", {}}, {"cpu", {}}, {"volume", {}}, {"notifications", {}}};
        config.center = {{"media", {}}, {"clock", {}}};
        config.right = {{"windows", {}}, {"tray", {}}, {"clock", {}}, {"no-such-widget", {}}};
        const auto generated =
            rmw::bar::generateBarSource(config, rmw::barapp::builtinKinds(), rmw::barapp::builtinSources());
        EXPECT_EQ(generated.unknown.size(), 1u);
        auto instance = compile(generated.source);
        instance->set_property("bar-background",
                               Value(slint::Brush(slint::Color::from_rgb_uint8(32, 32, 32))));
        instance->set_property("w6-text", Value(slint::SharedString("12:34")));
        instance->set_property("w5-title", Value(slint::SharedString("A song \u2014 An artist")));
        instance->set_property("w5-shown", Value(true));
        // Two windows in the list (what the provider sets).
        auto windows = std::make_shared<slint::VectorModel<Value>>();
        for (int i = 0; i < 2; ++i)
        {
            windows->push_back(
                Value(slint::interpreter::Struct{{"id", Value(static_cast<double>(i))},
                                                 {"name", Value(slint::SharedString("An app"))},
                                                 {"line", Value(slint::SharedString(i == 0 ? "term" : ""))},
                                                 {"icon", Value(slint::Image())},
                                                 {"mask", Value(true)},
                                                 {"attention", Value(false)},
                                                 {"active", Value(i == 0)}}));
        }
        instance->set_property("w7-windows", Value(std::shared_ptr<slint::Model<Value>>(windows)));
        // Two tray icons in the bar and three in the panel (what TrayWidget sets).
        auto icons = std::make_shared<slint::VectorModel<Value>>();
        for (int i = 0; i < 2; ++i)
        {
            icons->push_back(
                Value(slint::interpreter::Struct{{"id", Value(static_cast<double>(i))},
                                                 {"icon", Value(slint::Image())},
                                                 {"name", Value(slint::SharedString("Discord"))}}));
        }
        EXPECT_TRUE(instance->set_property("w8-icons", Value(std::shared_ptr<slint::Model<Value>>(icons))));
        EXPECT_TRUE(instance->set_property("w8-hidden-count", Value(3.0)));
        EXPECT_TRUE(instance->set_property("w8-arrow", Value(slint::SharedString("up"))));
        // What the providers read.
        EXPECT_EQ(instance->get_property("bar-thickness")->to_number(), 40.0);
        EXPECT_EQ(std::string_view(*instance->get_property("bar-edge")->to_string()),
                  position == rmw::domain::BarPosition::Bottom ? "bottom" : "left");
        const bool horizontal = position == rmw::domain::BarPosition::Bottom;
        HeadlessPlatform::last->resize(horizontal ? 800 : 48, horizontal ? 48 : 600);
        Surface surface;
        HeadlessPlatform::last->draw(surface, true, matteOf(instance));
        // Something other than the background was drawn (the start mark, the clock text).
        const auto pixels = surface.pixels();
        const std::uint32_t background = pixels[0];
        EXPECT_EQ(alphaOf(background), 255u);
        EXPECT_TRUE(std::ranges::any_of(pixels, [&](std::uint32_t p) { return p != background; }));
    }
}

TEST(BarSurface, DockSpacerSeparatorAndTextDrawAndAutoLengthFollowsThem)
{
    // M10: the new widgets compile and draw, across and along; a bar of length "auto" knows how
    // long it wants to be, and grows with what it shows.
    for (const auto position : {rmw::domain::BarPosition::Bottom, rmw::domain::BarPosition::Left})
    {
        rmw::domain::BarConfig config;
        config.position = position;
        config.length = {true, 100.0, true};
        config.center = {{"start", {}}, {"dock", {}}, {"separator", {}}, {"spacer", {}}, {"text", {}}};
        const auto generated =
            rmw::bar::generateBarSource(config, rmw::barapp::builtinKinds(), rmw::barapp::builtinSources());
        EXPECT_TRUE(generated.unknown.empty());
        auto instance = compile(generated.source);
        const auto apps = [](int count) {
            auto model = std::make_shared<slint::VectorModel<Value>>();
            for (int i = 0; i < count; ++i)
            {
                model->push_back(
                    Value(slint::interpreter::Struct{{"id", Value(static_cast<double>(i))},
                                                     {"name", Value(slint::SharedString("An app"))},
                                                     {"line", Value(slint::SharedString("web"))},
                                                     {"icon", Value(slint::Image())},
                                                     {"running", Value(i % 2 == 0)},
                                                     {"attention", Value(false)},
                                                     {"active", Value(i == 0)},
                                                     {"count", Value(i == 0 ? 2.0 : 1.0)}}));
            }
            return Value(std::shared_ptr<slint::Model<Value>>(model));
        };
        ASSERT_TRUE(instance->set_property("w1-apps", apps(2)));
        ASSERT_TRUE(instance->set_property("w4-text", Value(slint::SharedString("Miku"))));
        ASSERT_TRUE(instance->set_property("w4-glyph", Value(slint::SharedString("\xEE\xA3\x96")))); // E8D6
        instance->set_property("bar-radius", Value(16.0));
        const bool horizontal = position == rmw::domain::BarPosition::Bottom;
        HeadlessPlatform::last->resize(horizontal ? 700 : 60, horizontal ? 60 : 700);
        Surface surface;
        HeadlessPlatform::last->draw(surface, true, matteOf(instance));
        const double two = instance->get_property("content-length")->to_number().value();
        ASSERT_TRUE(instance->set_property("w1-apps", apps(6)));
        HeadlessPlatform::last->draw(surface, true, matteOf(instance));
        const double six = instance->get_property("content-length")->to_number().value();
        EXPECT_GT(two, 150.0);
        EXPECT_GT(six, two + 150.0) << "four more apps, about 50 px each";
        const auto pixels = surface.pixels();
        EXPECT_TRUE(std::ranges::any_of(pixels, [&](std::uint32_t p) { return p != pixels[0]; }));
    }
}

TEST(BarSurface, AnAppIsCarriedToAnotherPlaceOfTheDock)
{
    rmw::domain::BarConfig config;
    config.length = {true, 100.0, true};
    config.center = {{"dock", {}}};
    const auto generated =
        rmw::bar::generateBarSource(config, rmw::barapp::builtinKinds(), rmw::barapp::builtinSources());
    auto instance = compile(generated.source);
    auto apps = std::make_shared<slint::VectorModel<Value>>();
    for (int i = 0; i < 4; ++i)
    {
        apps->push_back(Value(slint::interpreter::Struct{{"id", Value(static_cast<double>(i))},
                                                         {"name", Value(slint::SharedString("An app"))},
                                                         {"line", Value(slint::SharedString("web"))},
                                                         {"icon", Value(slint::Image())},
                                                         {"mask", Value(false)},
                                                         {"running", Value(true)},
                                                         {"active", Value(false)},
                                                         {"attention", Value(false)},
                                                         {"count", Value(1.0)}}));
    }
    ASSERT_TRUE(instance->set_property("w0-apps", Value(std::shared_ptr<slint::Model<Value>>(apps))));
    ASSERT_TRUE(instance->set_property("w0-current", Value(-1.0)));
    std::vector<int> opened;
    std::vector<std::pair<int, int>> carried;
    const auto number = [](const Value& value) { return static_cast<int>(value.to_number().value_or(-1.0)); };
    ASSERT_TRUE(instance->set_callback("w0-open", [&](std::span<const Value> arguments) {
        opened.push_back(number(arguments[0]));
        return Value();
    }));
    ASSERT_TRUE(instance->set_callback("w0-carried", [&](std::span<const Value> arguments) {
        carried.emplace_back(number(arguments[0]), number(arguments[1]));
        return Value();
    }));
    instance->show();
    HeadlessPlatform::last->resize(700, 48);
    Surface surface;
    const auto draw = [&] { HeadlessPlatform::last->draw(surface, false, matteOf(instance)); };
    draw();
    auto& window = HeadlessPlatform::last->window();
    const auto at = [](float x) { return slint::LogicalPosition({x, 24.0F}); };
    constexpr auto kLeft = slint::PointerEventButton::Left;
    // Where each one is: what a click there opens.
    std::array<float, 4> first{};
    std::array<float, 4> last{};
    for (float x = 2.0F; x < 700.0F; x += 4.0F)
    {
        opened.clear();
        window.dispatch_pointer_move_event(at(x));
        window.dispatch_pointer_press_event(at(x), kLeft);
        window.dispatch_pointer_release_event(at(x), kLeft);
        if (!opened.empty())
        {
            const auto app = static_cast<std::size_t>(opened.front());
            ASSERT_LT(app, first.size());
            first[app] = first[app] == 0.0F ? x : first[app];
            last[app] = x;
        }
    }
    const auto middle = [&](std::size_t app) { return (first[app] + last[app]) / 2.0F; };
    ASSERT_GT(middle(0), 0.0F);
    ASSERT_GT(middle(3), middle(2));
    const auto drag = [&](float from, float to) {
        opened.clear();
        carried.clear();
        window.dispatch_pointer_move_event(at(from));
        window.dispatch_pointer_press_event(at(from), kLeft);
        for (int step = 1; step <= 5; ++step)
        {
            window.dispatch_pointer_move_event(at(from + (to - from) * static_cast<float>(step) / 5.0F));
            draw();
        }
        window.dispatch_pointer_release_event(at(to), kLeft);
        draw();
    };
    drag(middle(0), middle(2));
    EXPECT_EQ(carried, (std::vector<std::pair<int, int>>{{0, 2}}));
    EXPECT_TRUE(opened.empty()) << "a drag is not a click";
    drag(middle(2), middle(0));
    EXPECT_EQ(carried, (std::vector<std::pair<int, int>>{{2, 0}}));
    drag(middle(1), 690.0F);
    EXPECT_EQ(carried, (std::vector<std::pair<int, int>>{{1, 3}})) << "to the end, whatever is there";
    drag(middle(3), 2.0F);
    EXPECT_EQ(carried, (std::vector<std::pair<int, int>>{{3, 0}}));
    drag(middle(0), middle(1));
    EXPECT_EQ(carried, (std::vector<std::pair<int, int>>{{0, 1}})) << "one place, either way";
    drag(middle(1), middle(0));
    EXPECT_EQ(carried, (std::vector<std::pair<int, int>>{{1, 0}}));
    drag(middle(3), middle(0));
    EXPECT_EQ(carried, (std::vector<std::pair<int, int>>{{3, 0}}));
    drag(middle(1), middle(1) + 2.0F);
    EXPECT_TRUE(carried.empty());
    EXPECT_EQ(opened, std::vector<int>{1}) << "a hand that trembles still clicks";

    // The one in front has its name beside it: as far to the right as to the left, and it goes past it too.
    auto front = *apps->row_data(1)->to_struct();
    front.set_field("active", Value(true));
    front.set_field("name", Value(slint::SharedString("An app with a long name")));
    apps->set_row_data(1, Value(front));
    ASSERT_TRUE(instance->set_property("w0-current", Value(1.0)));
    ASSERT_TRUE(instance->set_property("w0-labels", Value(true)));
    for (int i = 0; i < 12; ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(40));
        slint::platform::update_timers_and_animations();
        draw();
    }
    const auto start =
        (700.0F - static_cast<float>(instance->get_property("content-length")->to_number().value())) / 2.0F;
    const float step = middle(1) - middle(0);
    const float ofFirst = start + step / 2.0F;
    const float ofFront = ofFirst + step;
    drag(ofFront, ofFront + step * 0.8F);
    EXPECT_EQ(carried, (std::vector<std::pair<int, int>>{{1, 2}})) << "its name is not in the way";
    drag(ofFront, ofFront - step * 0.8F);
    EXPECT_EQ(carried, (std::vector<std::pair<int, int>>{{1, 0}}));
    drag(ofFirst, ofFirst + step);
    EXPECT_TRUE(carried.empty()) << "over its icon, not past its middle yet";
    drag(ofFirst, 690.0F);
    EXPECT_EQ(carried, (std::vector<std::pair<int, int>>{{0, 3}}));
}

TEST(BarSurface, TheFormTakesWhatIsWritten)
{
    // (Up to v3.2.0 it did not compile, and nobody was told: no widget could be given a city, a task or a
    // note.)
    auto instance = compile(std::string(rmw::barapp::uiSource("prompt")));
    const auto words = [](std::string_view text) { return Value(slint::SharedString(text)); };
    ASSERT_TRUE(instance->set_property("heading", words("Which city?")));
    ASSERT_TRUE(instance->set_property("sign", words("partly")));
    ASSERT_TRUE(instance->set_property("label-1", words("City")));
    ASSERT_TRUE(instance->set_property("save", words("Save")));
    int accepted = 0;
    int dismissed = 0;
    std::vector<int> chosen;
    ASSERT_TRUE(instance->set_callback("accepted", [&](std::span<const Value>) {
        ++accepted;
        return Value();
    }));
    ASSERT_TRUE(instance->set_callback("dismiss", [&](std::span<const Value>) {
        ++dismissed;
        return Value();
    }));
    ASSERT_TRUE(instance->set_callback("chosen", [&](std::span<const Value> arguments) {
        chosen.push_back(static_cast<int>(arguments[0].to_number().value_or(-1.0)));
        return Value();
    }));
    instance->show();
    const auto length = [&](const char* property) {
        return static_cast<std::uint32_t>(instance->get_property(property)->to_number().value_or(0.0));
    };
    EXPECT_GT(length("want-height"), 100U);
    HeadlessPlatform::last->resize(length("want-width"), length("want-height"));
    Surface surface;
    HeadlessPlatform::last->draw(surface, false, matteOf(instance, "tint"));
    auto& window = HeadlessPlatform::last->window();
    window.dispatch_window_active_changed_event(true);
    ASSERT_TRUE(instance->invoke("start", {}).has_value());
    const auto press = [&](const slint::SharedString& key) {
        window.dispatch_key_press_event(key);
        window.dispatch_key_release_event(key);
    };
    const auto named = [](std::u8string_view key) {
        return slint::SharedString(std::string_view(reinterpret_cast<const char*>(key.data()), key.size()));
    };
    for (const char* const letter : {"S", "\u00e3", "o", " ", "P", "a", "u", "l", "o"})
    {
        press(slint::SharedString(letter));
    }
    EXPECT_EQ(std::string(*instance->get_property("value-1")->to_string()), "S\u00e3o Paulo");
    press(named(slint::platform::key_codes::Return));
    EXPECT_EQ(accepted, 1) << "Enter is enough, with one field";
    // The cities of that name: one is clicked.
    auto cities = std::make_shared<slint::VectorModel<Value>>();
    cities->push_back(words("Sao Paulo, Brazil"));
    cities->push_back(words("Sao Paulo, Portugal"));
    const auto before = length("want-height");
    ASSERT_TRUE(instance->set_property("choices", Value(std::shared_ptr<slint::Model<Value>>(cities))));
    HeadlessPlatform::last->draw(surface, false, matteOf(instance, "tint"));
    EXPECT_GT(length("want-height"), before + 60U);
    HeadlessPlatform::last->resize(length("want-width"), length("want-height"));
    HeadlessPlatform::last->draw(surface, false, matteOf(instance, "tint"));
    for (float y = 100.0F; y < static_cast<float>(length("want-height")) - 70.0F && chosen.empty(); y += 8.0F)
    {
        const slint::LogicalPosition at({160.0F, y});
        window.dispatch_pointer_move_event(at);
        window.dispatch_pointer_press_event(at, slint::PointerEventButton::Left);
        window.dispatch_pointer_release_event(at, slint::PointerEventButton::Left);
    }
    EXPECT_EQ(chosen, std::vector<int>{0});
    press(named(slint::platform::key_codes::Escape));
    EXPECT_EQ(dismissed, 1);
}

// ---- the panels of the network, the volume, the battery and the clock -----------------------------------

Value rowsOf(std::vector<Value> rows)
{
    return Value(
        std::shared_ptr<slint::Model<Value>>(std::make_shared<slint::VectorModel<Value>>(std::move(rows))));
}

// A panel as a person has it in front of them: clicks at a point, keys, and what it then asks for.
struct OpenPanel
{
    slint::ComponentHandle<slint::interpreter::ComponentInstance> instance;
    HeadlessWindow* window;
    std::vector<std::string> heard;

    explicit OpenPanel(const char* source)
        : instance(compile(std::string(rmw::barapp::uiSource(source))))
        , window(HeadlessPlatform::last)
    {
    }
    void hears(const char* callback)
    {
        ASSERT_TRUE(instance->set_callback(callback, [this, callback](std::span<const Value> arguments) {
            std::string line = callback;
            for (const Value& one : arguments)
            {
                if (const auto number = one.to_number())
                {
                    line += std::format(" {:.2g}", *number);
                }
                else if (const auto words = one.to_string())
                {
                    line += " " + std::string(*words);
                }
            }
            heard.push_back(line);
            return Value();
        })) << callback;
    }
    void set(const char* property, const Value& value)
    {
        EXPECT_TRUE(instance->set_property(property, value)) << property;
    }
    void say(const char* property, std::string_view words)
    {
        set(property, Value(slint::SharedString(words)));
    }
    float length(const char* property)
    {
        return static_cast<float>(instance->get_property(property)->to_number().value_or(0.0));
    }
    std::string word(const char* property)
    {
        return std::string(*instance->get_property(property)->to_string());
    }
    void draw()
    {
        for (int i = 0; i < 3; ++i) // rows ask for their place once they are there
        {
            window->resize(static_cast<std::uint32_t>(length("want-width")),
                           static_cast<std::uint32_t>(length("want-height")));
            Surface surface;
            window->draw(surface, false, matteOf(instance, "tint"));
            slint::platform::update_timers_and_animations();
        }
    }
    void click(float x, float y)
    {
        const slint::LogicalPosition at({x, y});
        window->window().dispatch_pointer_move_event(at);
        window->window().dispatch_pointer_press_event(at, slint::PointerEventButton::Left);
        window->window().dispatch_pointer_release_event(at, slint::PointerEventButton::Left);
        draw();
    }
    void press(const slint::SharedString& key)
    {
        window->window().dispatch_key_press_event(key);
        window->window().dispatch_key_release_event(key);
    }
    void press(std::u8string_view key)
    {
        press(slint::SharedString(std::string_view(reinterpret_cast<const char*>(key.data()), key.size())));
    }
    bool did(const std::string& line) { return std::ranges::find(heard, line) != heard.end(); }
};

Value networkRow(const char* name, bool joined, bool asks)
{
    return Value(slint::interpreter::Struct{{"name", Value(slint::SharedString(name))},
                                            {"note", Value(slint::SharedString(""))},
                                            {"bars", Value(2.0)},
                                            {"locked", Value(true)},
                                            {"saved", Value(joined)},
                                            {"joined", Value(joined)},
                                            {"busy", Value(false)},
                                            {"asks", Value(asks)}});
}

TEST(ControlPanelUi, ANetworkIsPickedAndItsPasswordTyped)
{
    OpenPanel panel("control");
    for (const char* callback : {"pick", "join", "put-away", "dismiss", "wifi-toggled"})
    {
        panel.hears(callback);
    }
    panel.say("section", "internet");
    panel.set("has-wifi", Value(true));
    panel.set("wifi-on", Value(true));
    panel.set("networks", rowsOf({networkRow("Casa", true, false), networkRow("Vizinho", false, false)}));
    panel.instance->show();
    panel.window->window().dispatch_window_active_changed_event(true);
    panel.instance->invoke("listen", {});
    panel.draw();
    // 12 around, a head of 54, rows of 44 with 2 between them.
    const float second = 12.0F + 54.0F + 46.0F + 22.0F;
    panel.click(100.0F, second);
    ASSERT_TRUE(panel.did("pick 1")) << "what was heard: " << panel.heard.size();
    const float before = panel.length("want-height");
    panel.set("networks", rowsOf({networkRow("Casa", true, false), networkRow("Vizinho", false, true)}));
    panel.say("chosen", "Vizinho");
    panel.draw();
    EXPECT_GT(panel.length("want-height"), before + 60.0F) << "the field and its buttons";
    for (const char* const letter : {"s", "e", "n", "h", "a", " ", "1", "2"})
    {
        panel.press(slint::SharedString(letter));
    }
    EXPECT_EQ(panel.word("secret"), "senha 12") << "the keyboard is the field's as soon as it is there";
    panel.press(slint::platform::key_codes::Return);
    EXPECT_TRUE(panel.did("join 1"));
    panel.say("trouble", "That is not the password. Check it and try again.");
    const float calm = panel.length("want-height");
    panel.draw();
    EXPECT_GE(panel.length("want-height"), calm);
    // Esc puts the password away; once more, the panel.
    panel.press(slint::platform::key_codes::Escape);
    EXPECT_TRUE(panel.did("put-away"));
    EXPECT_FALSE(panel.did("dismiss"));
    panel.say("chosen", "");
    panel.draw();
    panel.press(slint::platform::key_codes::Escape);
    EXPECT_TRUE(panel.did("dismiss")) << "the keyboard came back to the panel";
}

TEST(ControlPanelUi, ManyNetworksNeverMakeItHigherThanItsRoom)
{
    OpenPanel panel("control");
    panel.say("section", "internet");
    panel.set("has-wifi", Value(true));
    panel.set("has-battery", Value(true));
    panel.set("has-light", Value(true));
    panel.set("has-bluetooth", Value(true));
    panel.set("room", Value(560.0));
    std::vector<Value> rows;
    for (int i = 0; i < 40; ++i)
    {
        rows.push_back(networkRow(std::format("Rede {}", i).c_str(), i == 0, false));
    }
    panel.set("networks", rowsOf(std::move(rows)));
    panel.instance->show();
    panel.draw();
    EXPECT_LE(panel.length("want-height"), 560.0F);
    EXPECT_GT(panel.length("want-height"), 450.0F);
}

TEST(ControlPanelUi, TheSoundIsTurnedAndASectionOpensAndCloses)
{
    OpenPanel panel("control");
    for (const char* callback : {"level-moved", "mute-toggled", "output-picked"})
    {
        panel.hears(callback);
    }
    const auto output = [](const char* name, bool current) {
        return Value(slint::interpreter::Struct{{"name", Value(slint::SharedString(name))},
                                                {"sign", Value(slint::SharedString("volume"))},
                                                {"current", Value(current)}});
    };
    panel.set("outputs", rowsOf({output("Speakers", true), output("Headphones", false)}));
    panel.set("level", Value(0.2));
    panel.instance->show();
    panel.draw();
    const float closed = panel.length("want-height");
    const float line = 12.0F + 54.0F + 8.0F + 27.0F; // the middle of the sound's head
    panel.click(12.0F + 55.0F + 120.0F, line);
    ASSERT_FALSE(panel.heard.empty());
    EXPECT_TRUE(panel.heard.front().starts_with("level-moved 0.4") ||
                panel.heard.front().starts_with("level-moved 0.5"))
        << panel.heard.front();
    panel.click(12.0F + 27.0F, line);
    EXPECT_TRUE(panel.did("mute-toggled"));
    EXPECT_EQ(panel.word("section"), "");
    panel.click(panel.length("want-width") - 34.0F, line);
    EXPECT_EQ(panel.word("section"), "sound");
    EXPECT_GT(panel.length("want-height"), closed + 90.0F);
    panel.click(100.0F, line + 27.0F + 22.0F + 38.0F + 19.0F);
    EXPECT_TRUE(panel.did("output-picked 1"));
    panel.click(panel.length("want-width") - 34.0F, line);
    EXPECT_EQ(panel.word("section"), "");
}

TEST(CalendarPanelUi, TheMonthsGoByWithTheArrowsAndTheKeyboard)
{
    OpenPanel panel("calendar");
    for (const char* callback : {"turn", "toggled", "open-page", "dismiss"})
    {
        panel.hears(callback);
    }
    std::vector<Value> days;
    for (int i = 0; i < 42; ++i)
    {
        days.emplace_back(slint::interpreter::Struct{{"day", Value(static_cast<double>((i % 31) + 1))},
                                                     {"today", Value(i == 30)},
                                                     {"faint", Value(i > 30)},
                                                     {"rest", Value(i % 7 == 0)},
                                                     {"marked", Value(i == 24)}});
    }
    panel.set("days", rowsOf(std::move(days)));
    panel.say("number", "31");
    panel.instance->show();
    panel.window->window().dispatch_window_active_changed_event(true);
    panel.instance->invoke("listen", {});
    panel.draw();
    const float empty = panel.length("want-height");
    const float arrows = 16.0F + 62.0F + 12.0F + 16.0F;
    panel.click(panel.length("want-width") - 16.0F - 15.0F, arrows);
    EXPECT_TRUE(panel.did("turn 1"));
    panel.click(panel.length("want-width") - 16.0F - 30.0F - 2.0F - 15.0F, arrows);
    EXPECT_TRUE(panel.did("turn -1"));
    panel.heard.clear();
    panel.press(slint::platform::key_codes::RightArrow);
    EXPECT_TRUE(panel.did("turn 1"));
    panel.press(slint::platform::key_codes::Home);
    EXPECT_TRUE(panel.did("turn 0"));
    panel.set("agenda",
              rowsOf({Value(slint::interpreter::Struct{{"words", Value(slint::SharedString("P\u00e3o"))},
                                                       {"note", Value(slint::SharedString(""))},
                                                       {"task", Value(true)},
                                                       {"done", Value(false)}})}));
    panel.draw();
    EXPECT_GT(panel.length("want-height"), empty + 50.0F);
    panel.click(40.0F, panel.length("want-height") - 10.0F - 36.0F - 12.0F - 16.0F);
    EXPECT_TRUE(panel.did("toggled 0"));
    panel.press(slint::platform::key_codes::Escape);
    EXPECT_TRUE(panel.did("dismiss"));
}

// ---- end of the panels ----------------------------------------------------------------------------------

TEST(BarSurface, ADockBeingEditedIsAsLongAsItsPieces)
{
    // On a desktop PC the battery shows nothing on the bar, and has a tile while the bar is edited: the first
    // and the last piece were cut at the bar's ends.
    rmw::domain::BarConfig config;
    config.length = {true, 100.0, true};
    config.center = {{"clock", {}}, {"battery", {}}};
    const auto generated =
        rmw::bar::generateBarSource(config, rmw::barapp::builtinKinds(), rmw::barapp::builtinSources());
    auto instance = compile(generated.source);
    HeadlessPlatform::last->resize(400, 48);
    Surface surface;
    const auto length = [&] {
        HeadlessPlatform::last->draw(surface, false, matteOf(instance));
        return instance->get_property("content-length")->to_number().value();
    };
    const double itself = length();
    ASSERT_TRUE(instance->set_property("edit-length", Value(321.0)));
    EXPECT_DOUBLE_EQ(length(), itself) << "nobody edits it";
    auto pieces = std::make_shared<slint::VectorModel<Value>>();
    pieces->push_back(Value(slint::interpreter::Struct{{"at", Value(8.0)},
                                                       {"long", Value(305.0)},
                                                       {"picture", Value(slint::Image())},
                                                       {"icon", Value(slint::SharedString("battery"))},
                                                       {"gone", Value(false)}}));
    ASSERT_TRUE(instance->set_property("edit-items", Value(std::shared_ptr<slint::Model<Value>>(pieces))));
    ASSERT_TRUE(instance->set_property("editing", Value(true)));
    EXPECT_DOUBLE_EQ(length(), 321.0);
    ASSERT_TRUE(instance->set_property("editing", Value(false)));
    EXPECT_DOUBLE_EQ(length(), itself);
}

TEST(BarSurface, TheAppInFrontHasItsNameAndTheOthersTheirIconAlone)
{
    // The owner: a window's name was its path. The tile holds the app's name, and only the one in front.
    rmw::domain::BarConfig config;
    config.length = {true, 100.0, true};
    config.center = {{"windows", {}}};
    const auto generated =
        rmw::bar::generateBarSource(config, rmw::barapp::builtinKinds(), rmw::barapp::builtinSources());
    auto instance = compile(generated.source);
    const auto lengthWith = [&](const char* name, bool active, bool labels) {
        auto windows = std::make_shared<slint::VectorModel<Value>>();
        windows->push_back(Value(slint::interpreter::Struct{{"id", Value(0.0)},
                                                            {"name", Value(slint::SharedString(name))},
                                                            {"line", Value(slint::SharedString("term"))},
                                                            {"icon", Value(slint::Image())},
                                                            {"attention", Value(false)},
                                                            {"active", Value(active)}}));
        instance->set_property("w0-labels", Value(labels));
        instance->set_property("w0-windows", Value(std::shared_ptr<slint::Model<Value>>(windows)));
        HeadlessPlatform::last->resize(800, 48);
        Surface surface;
        HeadlessPlatform::last->draw(surface, false, matteOf(instance));
        settle();
        HeadlessPlatform::last->draw(surface, false, matteOf(instance));
        return instance->get_property("content-length")->to_number().value();
    };
    const double alone = lengthWith("Terminal", false, true);
    const double named = lengthWith("Terminal", true, true);
    EXPECT_GT(named, alone + 40.0);
    EXPECT_GT(lengthWith("Google Chrome", true, true), named + 20.0);
    EXPECT_NEAR(lengthWith("Google Chrome", true, false), alone, 1.0) << "labels = false: icons only";
    EXPECT_NEAR(lengthWith("Google Chrome", false, true), alone, 1.0);
}

TEST(BarSurface, TheNetworkIsAnIconAndNothingElse)
{
    rmw::domain::BarConfig config;
    config.length = {true, 100.0, true};
    config.center = {{"network", {}}};
    const auto generated =
        rmw::bar::generateBarSource(config, rmw::barapp::builtinKinds(), rmw::barapp::builtinSources());
    auto instance = compile(generated.source);
    ASSERT_TRUE(instance->set_property("w0-shown", Value(true)));
    ASSERT_TRUE(instance->set_property("w0-level", Value(-1.0)));
    ASSERT_TRUE(instance->set_property("w0-line", Value(slint::SharedString("wifi"))));
    HeadlessPlatform::last->resize(200, 40);
    Surface surface;
    HeadlessPlatform::last->draw(surface, false, matteOf(instance));
    EXPECT_LT(instance->get_property("content-length")->to_number().value(), 50.0);
    EXPECT_TRUE(
        std::ranges::any_of(surface.pixels(), [&](std::uint32_t p) { return p != surface.pixels()[0]; }));
}

TEST(BarSurface, TheTraysPanelGrowsWithItsIcons)
{
    auto instance = compile(std::string(rmw::barapp::trayPanelSource()));
    auto icons = std::make_shared<slint::VectorModel<Value>>();
    const auto add = [&] {
        icons->push_back(
            Value(slint::interpreter::Struct{{"id", Value(static_cast<double>(icons->row_count()))},
                                             {"icon", Value(slint::Image())},
                                             {"name", Value(slint::SharedString("Discord"))}}));
    };
    add();
    ASSERT_TRUE(instance->set_property("icons", Value(std::shared_ptr<slint::Model<Value>>(icons))));
    ASSERT_TRUE(instance->set_property("heading", Value(slint::SharedString("In the background"))));
    const auto side = [&](const char* name) { return instance->get_property(name)->to_number().value(); };
    const double narrow = side("want-width");
    const double low = side("want-height");
    EXPECT_GE(narrow, 180.0) << "the heading fits, even with one icon";
    for (int i = 0; i < 6; ++i)
    {
        add();
    }
    EXPECT_GT(side("want-width"), narrow);
    EXPECT_GT(side("want-height"), low) << "seven icons take two rows";
    HeadlessPlatform::last->resize(static_cast<std::uint32_t>(side("want-width")),
                                   static_cast<std::uint32_t>(side("want-height")));
    Surface surface;
    // Opaque to the corners: MenuWindow rounds it (Panel.hpp).
    HeadlessPlatform::last->draw(surface, false, [](bool) {});
    EXPECT_TRUE(
        std::ranges::any_of(surface.pixels(), [&](std::uint32_t p) { return p != surface.pixels()[0]; }));
}

TEST(BarSurface, ThePopupIsAsLargeAsItsRows)
{
    auto instance = compile(std::string(rmw::barapp::uiSource("popup")));
    const auto row = [](const char* id, const char* label, bool heading) {
        return Value(slint::interpreter::Struct{{"id", Value(slint::SharedString(id))},
                                                {"label", Value(slint::SharedString(label))},
                                                {"icon", Value(slint::SharedString("close"))},
                                                {"checked", Value(false)},
                                                {"danger", Value(false)},
                                                {"heading", Value(heading)}});
    };
    auto rows = std::make_shared<slint::VectorModel<Value>>();
    rows->push_back(row("", "Terminal", true));
    rows->push_back(row("new", "Open another window", false));
    ASSERT_TRUE(instance->set_property("items", Value(std::shared_ptr<slint::Model<Value>>(rows))));
    // Its rows are there once something has walked through them: what MenuWindow::settle() is for.
    const auto side = [&](const char* name) {
        HeadlessPlatform::last->window().dispatch_pointer_move_event(slint::LogicalPosition({0.0F, 0.0F}));
        HeadlessPlatform::last->window().dispatch_pointer_exit_event();
        return instance->get_property(name)->to_number().value();
    };
    const double low = side("want-height");
    rows->push_back(row("", "", false));
    rows->push_back(row("close", "Close window", false));
    EXPECT_GT(side("want-height"), low + 40.0);
    EXPECT_GE(side("want-width"), 190.0);
    std::string chosen;
    ASSERT_TRUE(instance->set_callback("choose", [&](std::span<const Value> arguments) {
        chosen = std::string(*arguments[0].to_string());
        return Value();
    }));
    HeadlessPlatform::last->resize(static_cast<std::uint32_t>(side("want-width")),
                                   static_cast<std::uint32_t>(side("want-height")));
    auto& window = HeadlessPlatform::last->window();
    const slint::LogicalPosition last({60.0F, static_cast<float>(side("want-height")) - 20.0F});
    window.dispatch_pointer_move_event(last);
    window.dispatch_pointer_press_event(last, slint::PointerEventButton::Left);
    window.dispatch_pointer_release_event(last, slint::PointerEventButton::Left);
    EXPECT_EQ(chosen, "close");
}

TEST(BarSurface, ATipWrapsItsWords)
{
    auto instance = compile(std::string(rmw::barapp::uiSource("tip")));
    const auto side = [&](const char* name) { return instance->get_property(name)->to_number().value(); };
    ASSERT_TRUE(instance->set_property("text", Value(slint::SharedString("Short"))));
    const double low = side("want-height");
    EXPECT_LT(side("want-width"), 120.0);
    ASSERT_TRUE(instance->set_property(
        "text",
        Value(slint::SharedString("A long title of a window that goes on and on, and on, and on until it "
                                  "takes more than the width a tip may have on the screen"))));
    EXPECT_LE(side("want-width"), 363.0);
    EXPECT_GT(side("want-height"), low + 10.0);
}

TEST(Panel, ItsCornersAreRoundAndItsShadowFallsOutside)
{
    rmw::barapp::PanelFrame frame;
    frame.resize(100, 60, 2, {.margin = 20, .radius = 12.0, .opacity = 1.0, .shadow = 0.4});
    ASSERT_EQ(frame.outerWidth(), 140u);
    ASSERT_EQ(frame.outerHeight(), 100u);
    ASSERT_EQ(frame.drawn().size(), std::size_t{200} * 120);
    std::ranges::fill(frame.drawn(), slint::Rgb8Pixel{200, 100, 50});
    std::vector<std::uint32_t> out(std::size_t{140} * 100);
    frame.composeAll(out);
    const auto at = [&](std::size_t x, std::size_t y) { return out[(y * 140) + x]; };
    EXPECT_EQ(at(70, 50), 0xFFC86432u) << "the middle is as Slint drew it";
    EXPECT_LT(alphaOf(at(20, 20)), 110u) << "the panel's own corner is cut round";
    EXPECT_GT(alphaOf(at(70, 85)), 20u) << "the shadow";
    EXPECT_EQ(at(70, 85) & 0xFFFFFFu, 0u) << "it is black";
    EXPECT_LT(alphaOf(at(0, 0)), 4u) << "and gone before the window's edge";
    // Only the part that changed is worked out again.
    std::ranges::fill(frame.drawn(), slint::Rgb8Pixel{0, 0, 0});
    frame.compose(out, {.x = 40, .y = 40, .width = 20, .height = 20});
    EXPECT_EQ(at(20 + 25, 20 + 25), 0xFF000000u);
    EXPECT_EQ(at(20 + 70, 20 + 25), 0xFFC86432u);
}

TEST(ScreenWatch, TellsWindowsSwitchersApart)
{
    using rmw::barapp::Switcher;
    using rmw::barapp::switcherOf;
    EXPECT_EQ(switcherOf(L"XamlExplorerHostIslandWindow", true), Switcher::AltTab);
    EXPECT_EQ(switcherOf(L"XamlExplorerHostIslandWindow", false), Switcher::TaskView);
    EXPECT_EQ(switcherOf(L"MultitaskingViewFrame", false), Switcher::TaskView);
    EXPECT_EQ(switcherOf(L"Chrome_WidgetWin_1", true), Switcher::None);
    EXPECT_EQ(switcherOf(L"", false), Switcher::None);
}

TEST(BarSurface, TheStartMenuCompilesAndDraws)
{
    // M11: the menu as it opens, then while searching, then with every app and the power list.
    auto instance = compile(std::string(rmw::barapp::startMenuSource()));
    auto apps = std::make_shared<slint::VectorModel<Value>>();
    for (int i = 0; i < 40; ++i)
    {
        apps->push_back(
            Value(slint::interpreter::Struct{{"id", Value(slint::SharedString(std::format("app{}", i)))},
                                             {"name", Value(slint::SharedString(std::format("App {}", i)))},
                                             {"icon", Value(slint::Image())}}));
    }
    const Value model{std::shared_ptr<slint::Model<Value>>(apps)};
    ASSERT_TRUE(instance->set_property("pinned", model));
    ASSERT_TRUE(instance->set_property("apps", model));
    ASSERT_TRUE(instance->set_property("user", Value(slint::SharedString("Ana"))));
    HeadlessPlatform::last->resize(640, 700);
    Surface surface;
    for (const auto& [property, value] :
         std::vector<std::pair<std::string, Value>>{{"query", Value(slint::SharedString())},
                                                    {"query", Value(slint::SharedString("App"))},
                                                    {"all-apps", Value(true)},
                                                    {"power-open", Value(true)}})
    {
        ASSERT_TRUE(instance->set_property(property, value)) << property;
        if (property == "query")
        {
            ASSERT_TRUE(instance->set_property("results", model));
        }
        HeadlessPlatform::last->draw(surface, false, [](bool) {});
        const auto pixels = surface.pixels();
        EXPECT_TRUE(std::ranges::any_of(pixels, [&](std::uint32_t p) { return p != pixels[0]; })) << property;
    }
}

TEST(BarSurface, TheStartZoneNeverRunsIntoTheCenter)
{
    // Found on a real desktop: many windows pushed the list under the centered clock.
    rmw::domain::BarConfig config;
    config.left = {{"start", {}}, {"windows", {}}};
    config.center = {{"clock", {}}};
    config.right = {{"clock", {}}};
    const auto generated =
        rmw::bar::generateBarSource(config, rmw::barapp::builtinKinds(), rmw::barapp::builtinSources());
    auto instance = compile(generated.source);
    auto windows = std::make_shared<slint::VectorModel<Value>>();
    for (int i = 0; i < 12; ++i)
    {
        windows->push_back(
            Value(slint::interpreter::Struct{{"id", Value(static_cast<double>(i))},
                                             {"name", Value(slint::SharedString("An app with a long name"))},
                                             {"line", Value(slint::SharedString("window"))},
                                             {"icon", Value(slint::Image())},
                                             {"attention", Value(false)},
                                             {"active", Value(i == 11)}}));
    }
    instance->set_property("w1-windows", Value(std::shared_ptr<slint::Model<Value>>(windows)));
    instance->set_property("w1-labels", Value(true));
    instance->set_property("w2-text", Value(slint::SharedString("12:34")));
    instance->set_property("w3-text", Value(slint::SharedString("05/10/2026")));
    HeadlessPlatform::last->resize(1200, 44);
    Surface surface;
    HeadlessPlatform::last->draw(surface, false, matteOf(instance));
    const auto startEnd = instance->get_property("layout-start-end")->to_number().value();
    const auto centerStart = instance->get_property("layout-center-start")->to_number().value();
    EXPECT_LE(startEnd, centerStart) << "the window list runs under the clock";
    EXPECT_GT(startEnd, 300.0); // and it still uses the room it has
}

TEST(PluginWidgetSource, WhatTheCheckerWritesCompiles)
{
    // The checker re-writes the source token by token: the result must still be Slint.
    const auto folder = std::filesystem::temp_directory_path() / "rmw-widget-source-test";
    std::filesystem::create_directories(folder / "icons");
    {
        std::ofstream(folder / "icons" / "play.svg")
            << R"(<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16"><rect width="16" height="16"/></svg>)";
    }
    constexpr std::string_view kWidget = R"slint(
import { Button } from "std-widgets.slint";
export struct Line { text: string, bold: bool }
component Icon inherits Image { width: 16px; height: 16px; }
export component NowPlaying inherits HorizontalLayout {
    in property <color> foreground;
    in property <bool> vertical;
    in property <string> title: "?";
    in property <[Line]> lines;
    callback toggle();
    spacing: 6px;
    Icon { source: @image-url("icons/play.svg"); }
    Text { text: "\{root.title} (\{root.lines.length})"; color: root.foreground; }
    for line[i] in root.lines: Text { text: line.text; font-weight: line.bold ? 700 : 400; }
    for i in 3: Rectangle { width: 2px; background: #ff000080; }
    Button { text: "x"; clicked => { root.toggle(); } }
}
)slint";
    rmw::bar::WidgetSourceOptions options;
    options.prefix = "Rmwp1";
    options.component = "NowPlaying";
    options.resolveImage = [&folder](std::string_view path) -> rmw::Result<std::string> {
        return (folder / std::filesystem::path(path)).generic_string();
    };
    const auto checked = rmw::bar::checkWidgetSource(kWidget, "widget.slint", options);
    ASSERT_TRUE(checked.has_value()) << checked.error().message();
    std::string source = "import { Button } from \"std-widgets.slint\";\n" + checked->source;
    source += std::format("export component Test inherits Window {{ width: 300px; height: 40px; {} {{ title: "
                          "\"playing\"; lines: [{{ text: \"a\", bold: true }}]; }} }}\n",
                          checked->component);
    auto instance = compile(source);
    HeadlessPlatform::last->resize(300, 40);
    Surface surface;
    HeadlessPlatform::last->draw(surface, false, [](bool) {});
    std::filesystem::remove_all(folder);
}

TEST(PluginWidgetSource, EveryExampleWidgetCompilesInABar)
{
    // plugins/examples: what `rmw plugin validate` cannot check (it has no Slint) is checked here.
    const std::filesystem::path examples = std::filesystem::path(RMW_SOURCE_DIR) / "plugins" / "examples";
    std::vector<rmw::bar::PlanPlugin> plugins;
    rmw::domain::BarConfig config;
    for (const auto& entry : std::filesystem::directory_iterator(examples))
    {
        if (!std::filesystem::exists(entry.path() / "widget.slint"))
        {
            continue;
        }
        const auto toml = std::filesystem::path(entry.path() / "plugin.toml");
        rmw::domain::Diagnostics diagnostics;
        std::ifstream file(toml, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        const auto manifest = rmw::domain::parsePluginManifest(text, diagnostics, {});
        ASSERT_TRUE(manifest.has_value()) << toml.string();
        plugins.push_back({manifest->id, std::filesystem::absolute(entry.path()), false});
        config.right.push_back({manifest->id, {}});
    }
    ASSERT_GE(plugins.size(), 6u);
    rmw::barapp::PluginWidgets widgets;
    widgets.load(plugins);
    ASSERT_EQ(widgets.all().size(), plugins.size()) << "some example widget did not load (see the log)";
    const auto kinds = widgets.kinds();
    const auto generated =
        rmw::bar::generateBarSource(config, kinds, widgets.sources(rmw::barapp::builtinSources()));
    EXPECT_TRUE(generated.unknown.empty());
    auto instance = compile(generated.source);
    HeadlessPlatform::last->resize(1600, 44);
    // Values as the host would send them, converted by the bar.
    for (const auto& slot : generated.slots)
    {
        const auto* widget = widgets.find(slot.kind->id);
        ASSERT_NE(widget, nullptr);
        for (const auto& property : widget->manifest.properties)
        {
            rmw::domain::Value value;
            using rmw::domain::WidgetType;
            if (!property.type.array && property.type.structName.empty())
            {
                switch (property.type.type)
                {
                case WidgetType::String:
                    value = rmw::domain::Value{std::string("text")};
                    break;
                case WidgetType::Int:
                    value = rmw::domain::Value{std::int64_t{3}};
                    break;
                case WidgetType::Float:
                case WidgetType::Length:
                    value = rmw::domain::Value{0.5};
                    break;
                case WidgetType::Bool:
                    value = rmw::domain::Value{true};
                    break;
                case WidgetType::Color:
                    value = rmw::domain::Value{std::string("#ff0000")};
                    break;
                case WidgetType::Image:
                    value = rmw::domain::Value{std::string()};
                    break;
                }
            }
            else
            {
                value = rmw::domain::Value{rmw::domain::Value::Array{}};
            }
            auto converted = widgets.convert(*widget, property.type, value);
            ASSERT_TRUE(converted.has_value()) << slot.kind->id << "." << property.name;
            EXPECT_TRUE(instance->set_property(std::format("{}-{}", slot.prefix, property.name), *converted))
                << slot.kind->id << "." << property.name;
        }
    }
    Surface surface;
    HeadlessPlatform::last->draw(surface, false, matteOf(instance));
}

TEST(PluginWidgetSource, SlintErrorsPointAtThePluginsOwnLine)
{
    // What the checks let through but Slint refuses: the bar tries the widget alone and reports
    // Slint's message at the line of widget.slint (BarApp::leaveOutBrokenWidgets).
    const auto folder = std::filesystem::temp_directory_path() / "rmw-broken-widget-test";
    std::filesystem::create_directories(folder);
    {
        std::ofstream(folder / "plugin.toml") << R"(schema = 1
[plugin]
id      = "io.github.test.broken"
name    = "Broken"
version = "1.0.0"
api     = "^1.0"
kind    = ["bar.widget"]
[widget]
ui        = "widget.slint"
component = "Broken"
[widget.properties]
text = "string"
)";
        std::ofstream(folder / "widget.slint") << R"(// line 1
/* a comment
   on two lines */
import { Button } from "std-widgets.slint";
export component Broken inherits Rectangle {
    in property <string> text;
    Text { text: root.missing; }
}
)";
    }
    rmw::barapp::PluginWidgets widgets;
    widgets.load({{"io.github.test.broken", folder, false}});
    ASSERT_EQ(widgets.all().size(), 1u);
    const auto& widget = *widgets.all().front();

    rmw::domain::BarConfig config;
    config.right.push_back({widget.id, {}});
    std::vector<rmw::bar::WidgetKind> kinds(rmw::barapp::builtinKinds().begin(),
                                            rmw::barapp::builtinKinds().end());
    kinds.push_back(widget.kind);
    const auto generated = rmw::bar::generateBarSource(
        config, kinds, rmw::barapp::PluginWidgets::sourcesWith(widget, rmw::barapp::builtinSources()));
    slint::interpreter::ComponentCompiler compiler;
    EXPECT_FALSE(compiler.build_from_source(generated.source, "bar.slint").has_value());
    const std::size_t before = rmw::barapp::PluginWidgets::lineBefore(generated.source, widget.id);
    ASSERT_GT(before, 0u);
    std::size_t errors = 0;
    for (const auto& diagnostic : compiler.diagnostics())
    {
        if (diagnostic.level == slint::interpreter::DiagnosticLevel::Error)
        {
            ++errors;
            EXPECT_EQ(diagnostic.line - before, 7u) << std::string_view(diagnostic.message);
        }
    }
    EXPECT_GE(errors, 1u);

    widgets.remove(widget.id);
    EXPECT_TRUE(widgets.all().empty());
    std::filesystem::remove_all(folder);
}

TEST(BarClock, FormatsSafely)
{
    EXPECT_TRUE(std::regex_match(rmw::barapp::formatClock("%H:%M"), std::regex(R"(\d\d:\d\d)")));
    EXPECT_TRUE(std::regex_match(rmw::barapp::formatClock("%d/%m/%Y"), std::regex(R"(\d\d/\d\d/\d{4})")));
    EXPECT_EQ(rmw::barapp::formatClock("100%% %Q %"), "100% %Q %");
    EXPECT_FALSE(rmw::barapp::formatClock("%A").empty()); // the user's language
}

TEST(BarApps, KnownProgramsHaveALineIcon)
{
    using rmw::barapp::lineIconOf;
    EXPECT_EQ(lineIconOf("chrome.exe", L"Chrome"), "web");
    EXPECT_EQ(lineIconOf("Explorer.EXE", L"Microsoft.Windows.Explorer"), "files");
    EXPECT_EQ(lineIconOf("WindowsTerminal.exe", L"Microsoft.WindowsTerminal_8wekyb3d8bbwe!App"), "term");
    // A Store app's window belongs to a host: its id says who it is.
    EXPECT_EQ(lineIconOf("ApplicationFrameHost.exe", L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App"),
              "calc");
    EXPECT_EQ(lineIconOf("some-game.exe", LR"(C:\Games\some-game.exe)"), "");
    EXPECT_EQ(lineIconOf("", L""), "");
    // Every name leads to a picture: an unknown one shows the generic window, a wrong one would too.
    const std::string_view sources = rmw::barapp::builtinSources();
    for (const std::string_view program :
         {"chrome", "explorer", "cmd", "code", "notepad", "spotify", "vlc", "photos", "mspaint", "discord",
          "outlook", "steam", "systemsettings", "taskmgr", "calc", "winstore.app"})
    {
        const std::string_view line = lineIconOf(program, L"");
        ASSERT_FALSE(line.empty()) << program;
        EXPECT_NE(sources.find(std::format("name == \"{}\"", line)), std::string_view::npos) << line;
    }
}

TEST(BarApps, NamesArePeoplesNames)
{
    EXPECT_EQ(rmw::barapp::tidyAppName("Google Chrome"), "Google Chrome");
    EXPECT_EQ(rmw::barapp::tidyAppName("discord.exe"), "Discord");
    EXPECT_EQ(rmw::barapp::tidyAppName("  Terminal "), "Terminal");
    EXPECT_EQ(rmw::barapp::tidyAppName(".exe"), "");
    EXPECT_EQ(rmw::barapp::tidyAppName(""), "");
}

rmw::providers::IconPixels picture(int side, const std::function<std::array<std::uint8_t, 4>(int, int)>& at)
{
    rmw::providers::IconPixels out;
    out.width = side;
    out.height = side;
    for (int y = 0; y < side; ++y)
    {
        for (int x = 0; x < side; ++x)
        {
            const auto pixel = at(x, y);
            out.rgba.insert(out.rgba.end(), pixel.begin(), pixel.end());
        }
    }
    return out;
}

TEST(BarApps, AnIconInOneColorKeepsWhatItShows)
{
    const auto alpha = [](const rmw::providers::IconPixels& icon, int x, int y) {
        return static_cast<int>(
            icon.rgba[((static_cast<std::size_t>(y) * static_cast<std::size_t>(icon.width)) +
                       static_cast<std::size_t>(x)) *
                          4 +
                      3]);
    };
    // A white cross on a blue square: the cross.
    const auto plate = rmw::barapp::oneColor(picture(32, [](int x, int y) -> std::array<std::uint8_t, 4> {
        const bool cross = (x > 13 && x < 18 && y > 5 && y < 26) || (y > 13 && y < 18 && x > 5 && x < 26);
        return cross ? std::array<std::uint8_t, 4>{255, 255, 255, 255}
                     : std::array<std::uint8_t, 4>{20, 60, 200, 255};
    }));
    EXPECT_GT(alpha(plate, 16, 16), 240);
    EXPECT_LT(alpha(plate, 3, 3), 60);
    // A dark shape alone: still there, on any bar.
    const auto shape = rmw::barapp::oneColor(picture(32, [](int x, int y) -> std::array<std::uint8_t, 4> {
        const bool inside = x > 10 && x < 21 && y > 4 && y < 27;
        return {10, 10, 10, static_cast<std::uint8_t>(inside ? 255 : 0)};
    }));
    EXPECT_EQ(alpha(shape, 15, 15), 255);
    EXPECT_EQ(alpha(shape, 1, 1), 0);
    // A plain square: whole, not an empty tile.
    const auto plain = rmw::barapp::oneColor(
        picture(16, [](int, int) -> std::array<std::uint8_t, 4> { return {200, 30, 30, 255}; }));
    EXPECT_EQ(alpha(plain, 8, 8), 255);
    EXPECT_TRUE(rmw::barapp::oneColor({}).empty());
}

TEST(BarTray, ThePanelOpensOverTheBarNextToTheClick)
{
    using enum rmw::domain::BarPosition;
    using rmw::bar::Rect;
    using rmw::barapp::panelRect;
    const Rect work{0, 0, 1920, 1032};
    EXPECT_EQ(panelRect(Bottom, {0, 1032, 1920, 1080}, work, 1000, 1056, 300, 200, 8),
              (Rect{850, 824, 1150, 1024}));
    // Near the corner it stays on the screen.
    EXPECT_EQ(panelRect(Bottom, {0, 1032, 1920, 1080}, work, 1900, 1056, 300, 200, 8),
              (Rect{1612, 824, 1912, 1024}));
    EXPECT_EQ(panelRect(Top, {0, 0, 1920, 30}, {0, 30, 1920, 1080}, 1900, 15, 300, 200, 8),
              (Rect{1612, 38, 1912, 238}));
    EXPECT_EQ(panelRect(Left, {0, 0, 52, 1080}, {52, 0, 1920, 1080}, 26, 900, 300, 200, 8),
              (Rect{60, 800, 360, 1000}));
    EXPECT_EQ(panelRect(Right, {1868, 0, 1920, 1080}, {0, 0, 1868, 1080}, 1900, 20, 300, 200, 8),
              (Rect{1560, 8, 1860, 208}));
}

// What starts over with each line of a song (or each photo) moves even when the screen is drawn some turns of
// the loop after it began: seen in a film of a real screen, where every line came all at once.
TEST(BarMotion, TheNextLineOfASongComesUpAtTheScreensOwnPace)
{
    auto instance = compile(std::string(rmw::barapp::uiSource("island")));
    HeadlessWindow* const window = HeadlessPlatform::last;
    const auto words = [](std::string_view text) { return Value(slint::SharedString(text)); };
    const auto sing = [&](int turn, std::string_view line) {
        instance->set_property("music",
                               Value(slint::interpreter::Struct{{"title", words("A song")},
                                                                {"artist", words("Somebody")},
                                                                {"has-cover", Value(false)},
                                                                {"cover", Value(slint::Image())},
                                                                {"small", Value(slint::Image())},
                                                                {"playing", Value(true)},
                                                                {"progress", Value(0.3)},
                                                                {"past", words("1:00")},
                                                                {"whole", words("4:00")},
                                                                {"empty", words("")},
                                                                {"lyrics", words("on")},
                                                                {"line", words(line)},
                                                                {"next", words("and what comes after")},
                                                                {"turn", Value(static_cast<double>(turn))}}));
    };
    instance->set_property("tab", words("music"));
    instance->set_property("open", Value(1.0));
    instance->set_property("tint", Value(slint::Brush(slint::Color::from_rgb_uint8(0, 0, 0))));
    instance->set_property("foreground", Value(slint::Brush(slint::Color::from_rgb_uint8(255, 255, 255))));
    sing(1, "the first line of it");
    instance->show();
    constexpr std::uint32_t kWide = 500;
    window->resize(kWide, 276);
    Surface surface;
    // How much light there is where the words are.
    const auto light = [&] {
        window->draw(surface, false, [](bool) {});
        std::uint64_t sum = 0;
        for (const std::uint32_t pixel :
             surface.pixels().subspan(std::size_t{200} * kWide, std::size_t{60} * kWide))
        {
            sum += pixel & 0xFFU;
        }
        return sum;
    };
    settle();
    EXPECT_GT(light(), 0u);
    sing(2, "the second line of it");
    for (int turn = 0; turn < 4; ++turn)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(3));
        slint::platform::update_timers_and_animations();
    }
    const std::uint64_t first = light();
    settle();
    const std::uint64_t there = light();
    EXPECT_LT(first, there * 3 / 4) << "it was there at once";
}

TEST(BarWindows10, ARoundBarGoesWithoutBlurWhereWindowsRoundsNothing)
{
    rmw::domain::BarConfig bar;
    bar.background.kind = rmw::domain::BarBackground::Kind::Acrylic;
    bar.radius = 8;
    EXPECT_TRUE(rmw::barapp::blursBehind(bar, true));
    EXPECT_FALSE(rmw::barapp::blursBehind(bar, false));
    bar.radius = 0;
    EXPECT_TRUE(rmw::barapp::blursBehind(bar, false));
    bar.radius = 20;
    EXPECT_FALSE(rmw::barapp::blursBehind(bar, true));
}

TEST(BarWindows10, NothingDrawsWithAFontOnlyWindows11Has)
{
    for (const std::string_view source :
         {rmw::barapp::builtinSources(), rmw::barapp::startMenuSource(), rmw::barapp::trayPanelSource()})
    {
        EXPECT_EQ(source.find("Segoe Fluent"), std::string_view::npos);
    }
}

TEST(BarWindows10, VirtualDesktopsAreReadInBothPlaces)
{
    const auto keys = rmw::providers::virtualDesktopKeys();
    EXPECT_TRUE(keys.list.ends_with(L"VirtualDesktops"));
    EXPECT_NE(keys.session.find(L"SessionInfo"), std::wstring::npos);
    const auto desktops = rmw::providers::readVirtualDesktops();
    EXPECT_GE(desktops.count, 1);
    EXPECT_LT(desktops.current, desktops.count);
}

} // namespace
