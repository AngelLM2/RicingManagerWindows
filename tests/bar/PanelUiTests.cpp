// The panels of the network, the volume, the battery and the clock, clicked and typed in without a window.

#include "BuiltUi.hpp"
#include "Headless.hpp"

#include <gtest/gtest.h>
#include <slint-interpreter.h>
#include <slint-platform.h>

#include <algorithm>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{

using slint::interpreter::Value;

Value rowsOf(std::vector<Value> rows)
{
    return Value(
        std::shared_ptr<slint::Model<Value>>(std::make_shared<slint::VectorModel<Value>>(std::move(rows))));
}

// A panel as a person has it in front of them: clicks at a point, keys, and what it then asks for.
struct OpenPanel
{
    rmw::barapp::Ui instance;
    rmw::test::HeadlessWindow* window = nullptr;
    std::vector<std::string> heard;

    explicit OpenPanel(const char* screen)
    {
        rmw::test::ensureHeadless();
        instance = rmw::barapp::makeUi(screen);
        window = rmw::test::HeadlessPlatform::last;
    }
    ~OpenPanel() { instance->hide(); }
    OpenPanel(const OpenPanel&) = delete;
    OpenPanel& operator=(const OpenPanel&) = delete;
    OpenPanel(OpenPanel&&) = delete;
    OpenPanel& operator=(OpenPanel&&) = delete;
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
            static_cast<void>(window->picture());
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
    for (const char* callback : {"pick", "join", "put-away", "dismiss", "wifi-toggled", "typed"})
    {
        panel.hears(callback);
    }
    panel.say("section", "internet");
    panel.set("has-wifi", Value(true));
    panel.set("wifi-on", Value(true));
    panel.set("networks", rowsOf({networkRow("Casa", true, false), networkRow("Vizinho", false, false)}));
    panel.instance->show();
    panel.window->window().dispatch_window_active_changed_event(true);
    panel.instance->invoke("listen");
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
    EXPECT_TRUE(panel.did("typed")) << "what was wrong with the last one goes away";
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

TEST(ControlPanelUi, WhatIsWrongCanBeReadOnALightLookToo)
{
    OpenPanel panel("control");
    const auto green = [&](std::uint32_t ink) {
        panel.set("foreground", Value(slint::Brush(slint::Color::from_argb_encoded(0xFF000000U | ink))));
        return panel.instance->get_property("trouble-ink")->to_brush()->color().green();
    };
    EXPECT_LT(green(0x3A2F5A), 0x60) << "a deep red on a light ground";
    EXPECT_GT(green(0xE4E9FB), 0x80) << "a pale one on a dark ground";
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
    panel.instance->invoke("listen");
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

} // namespace
