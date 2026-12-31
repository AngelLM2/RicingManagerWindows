// Draws the five styles of bar without Windows: the widgets as they are, the root rmw-bar would generate,
// sample data, over a plain wallpaper. For looking beside the prototype while drawing.
//
//   barpreview <out-prefix> [scale] [hover-x/hover-y]
//
// Writes <out-prefix>-<style>.ppm, and <out-prefix>-tray.ppm (the tray's panel) and
// <out-prefix>-start.ppm (the Start menu). Build: see README.md.
#define SLINT_FEATURE_INTERPRETER
#include "EmbeddedUi.hpp"
#include "WidgetKinds.hpp"

#include <slint-interpreter.h>
#include <slint-platform.h>

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

namespace
{

using slint::interpreter::Struct;
using slint::interpreter::Value;
using Model = slint::VectorModel<Value>;

class Adapter : public slint::platform::WindowAdapter
{
public:
    slint::PhysicalSize size() override { return m_size; }
    slint::platform::AbstractRenderer& renderer() override { return m_renderer; }
    void resize(float width, float height, float scale)
    {
        m_size = slint::PhysicalSize(
            {static_cast<std::uint32_t>(width * scale), static_cast<std::uint32_t>(height * scale)});
        window().dispatch_scale_factor_change_event(scale);
        window().dispatch_resize_event(slint::LogicalSize({width, height}));
    }
    void save(const std::string& file)
    {
        std::vector<slint::Rgb8Pixel> pixels(static_cast<std::size_t>(m_size.width) * m_size.height);
        m_renderer.render(pixels, m_size.width);
        std::ofstream out(file, std::ios::binary);
        out << "P6\n" << m_size.width << " " << m_size.height << "\n255\n";
        out.write(reinterpret_cast<const char*>(pixels.data()),
                  static_cast<std::streamsize>(pixels.size() * 3));
    }

private:
    slint::platform::SoftwareRenderer m_renderer{
        slint::platform::SoftwareRenderer::RepaintBufferType::NewBuffer};
    slint::PhysicalSize m_size{slint::Size<std::uint32_t>{1, 1}};
};

class Platform : public slint::platform::Platform
{
public:
    static inline Adapter* last = nullptr;
    std::unique_ptr<slint::platform::WindowAdapter> create_window_adapter() override
    {
        auto adapter = std::make_unique<Adapter>();
        last = adapter.get();
        return adapter;
    }
};

struct Look
{
    std::uint32_t tint, ink, accent, on, wall1, wall2;
    double opacity;
};

struct Case
{
    std::string name;
    rmw::domain::BarPosition position;
    float width, height;
    double radius;
    Look look;
    std::vector<std::string> left, center, right;
    bool fit = false;
    bool thick = false; // room for the day of the week
};

slint::Color rgb(std::uint32_t c, double alpha = 1.0)
{
    return slint::Color::from_argb_uint8(static_cast<std::uint8_t>(alpha * 255),
                                         static_cast<std::uint8_t>(c >> 16U),
                                         static_cast<std::uint8_t>(c >> 8U), static_cast<std::uint8_t>(c));
}

void pass(int ms)
{
    for (int left = ms; left > 0; left -= 16)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        slint::platform::update_timers_and_animations();
    }
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: barpreview <out-prefix> [scale] [hover-x/hover-y]\n";
        return 2;
    }
    using enum rmw::domain::BarPosition;
    const Look diva{0x0B1026, 0xE8FCFF, 0x2CD5C4, 0x04211E, 0x5B3F9A, 0x14506A, 0.88};
    const Look mocha{0x181825, 0xE4E9FB, 0xF5C2E7, 0x3A1F33, 0x5B3F9A, 0x14506A, 0.82};
    const Look tokyo{0x24283B, 0xDDE3FB, 0x7AA2F7, 0x10131F, 0x5B3F9A, 0x14506A, 0.86};
    const Look sakura{0xFFFAF3, 0x453F62, 0xA3506A, 0xFFFAF3, 0x5B3F9A, 0x14506A, 0.96};
    const std::vector<Case> cases = {
        {"windows",
         Bottom,
         1090,
         48,
         0,
         diva,
         {},
         {"start", "windows"},
         {"tray", "network", "volume", "battery", "clock"},
         false,
         true},
        {"dock",
         Bottom,
         0,
         60,
         20,
         mocha,
         {},
         {"start", "dock", "separator", "tray", "clock"},
         {},
         true,
         true},
        {"island",
         Top,
         0,
         38,
         19,
         tokyo,
         {},
         {"start", "windows", "separator", "media", "volume", "network", "battery", "clock"},
         {},
         true},
        {"status",
         Top,
         1090,
         30,
         0,
         sakura,
         {"start", "desktops", "windows"},
         {"clock"},
         {"cpu", "memory", "network", "volume", "battery", "tray"}},
        {"side",
         Left,
         52,
         866,
         0,
         diva,
         {"start", "desktops", "windows"},
         {},
         {"tray", "volume", "network", "battery", "clock"}},
    };
    const float scale = argc > 2 ? std::stof(argv[2]) : 2.0F;
    const std::string prefix = argv[1];
    slint::platform::set_platform(std::make_unique<Platform>());

    const auto make = [](const std::string& source) {
        slint::interpreter::ComponentCompiler compiler;
        const auto definition = compiler.build_from_source(source, "bar.slint");
        for (const auto& d : compiler.diagnostics())
        {
            std::cerr << d.line << ":" << d.column << ": " << std::string(d.message) << "\n";
        }
        if (!definition)
        {
            std::exit(1);
        }
        auto made = definition->create();
        // Once for every window, as rmw-bar does.
        static bool registered = false;
        if (const auto font = rmw::barapp::barFont(); !std::exchange(registered, true))
        {
            if (const auto problem = Platform::last->window().window_handle().register_font_from_data(
                    font.data(), font.size()))
            {
                std::cerr << "font: " << std::string(*problem) << "\n";
            }
        }
        return made;
    };
    const auto hover = [&] {
        if (argc > 3)
        {
            float x = 0;
            float y = 0;
            std::sscanf(argv[3], "%f/%f", &x, &y);
            Platform::last->window().dispatch_pointer_move_event(slint::LogicalPosition({x, y}));
            pass(300);
        }
    };
    const auto apps = [](bool dock, int count) {
        auto model = std::make_shared<Model>();
        const std::vector<std::pair<const char*, const char*>> all = {{"Terminal", "term"},
                                                                      {"Navegador", "web"},
                                                                      {"Arquivos", "files"},
                                                                      {"Editor", "code"},
                                                                      {"Música", "music"}};
        for (int i = 0; i < count; ++i)
        {
            Struct item{{"id", Value(double(i))},
                        {"name", Value(slint::SharedString(all[i].first))},
                        {"line", Value(slint::SharedString(all[i].second))},
                        {"icon", Value(slint::Image())},
                        {"mask", Value(false)},
                        {"active", Value(i == 0)}};
            if (dock)
            {
                item.set_field("running", Value(true));
                item.set_field("count", Value(1.0));
            }
            model->push_back(Value(item));
        }
        return Value(std::shared_ptr<slint::Model<Value>>(model));
    };
    for (const auto& c : cases)
    {
        rmw::domain::BarConfig config;
        config.position = c.position;
        const auto items = [](const std::vector<std::string>& ids) {
            std::vector<rmw::domain::BarItem> out;
            for (const auto& id : ids)
            {
                out.push_back({id, {}});
            }
            return out;
        };
        config.left = items(c.left);
        config.center = items(c.center);
        config.right = items(c.right);
        const bool upright = c.position == Left;
        auto generated =
            rmw::bar::generateBarSource(config, rmw::barapp::builtinKinds(), rmw::barapp::builtinSources());
        auto bar = make(generated.source);
        bar->set_property("bar-matte", Value(slint::Brush(rgb(upright ? c.look.wall1 : 0x3B4783))));
        bar->set_property("bar-background", Value(slint::Brush(rgb(c.look.tint, c.look.opacity))));
        bar->set_property("bar-foreground", Value(slint::Brush(rgb(c.look.ink))));
        bar->set_property("bar-accent", Value(slint::Brush(rgb(c.look.accent))));
        bar->set_property("bar-on", Value(slint::Brush(rgb(c.look.on))));
        bar->set_property("bar-radius", Value(c.radius));
        for (const auto& slot : generated.slots)
        {
            const auto set = [&](const char* name, Value value) {
                if (!bar->set_property(slot.prefix + "-" + name, value))
                {
                    std::cerr << "no such property: " << slot.kind->id << "." << name << "\n";
                }
            };
            const auto text = [&](const char* name, const char* value) {
                set(name, Value(slint::SharedString(value)));
            };
            const std::string_view id = slot.kind->id;
            if (id == "windows" || id == "dock")
            {
                set(id == "dock" ? "apps" : "windows", apps(id == "dock", id == "dock" ? 5
                                                                          : upright    ? 3
                                                                                       : 4));
                set("labels", Value(true));
            }
            else if (id == "desktops")
            {
                auto model = std::make_shared<Model>();
                for (int i = 0; i < 4; ++i)
                {
                    model->push_back(Value(Struct{{"index", Value(double(i))}, {"active", Value(i == 1)}}));
                }
                set("desktops", Value(std::shared_ptr<slint::Model<Value>>(model)));
            }
            else if (id == "clock")
            {
                text("text", "23:47");
                text("date", c.thick ? "dom, 27 dez" : "27 dez");
                auto parts = std::make_shared<Model>();
                parts->push_back(Value(slint::SharedString("23")));
                parts->push_back(Value(slint::SharedString("47")));
                set("parts", Value(std::shared_ptr<slint::Model<Value>>(parts)));
            }
            else if (id == "media")
            {
                text("title", "Chuva em Shibuya");
                set("shown", Value(true));
                set("playing", Value(true));
                set("progress", Value(0.6));
            }
            else if (id == "tray")
            {
                set("hidden-count", Value(3.0));
                text("arrow", c.position == Top ? "down" : upright ? "right" : "up");
            }
            else if (id != "start" && id != "separator")
            {
                set("show-text", Value(true));
                set("shown", Value(true));
                text("line", id == "network" ? "wifi" : std::string(id).c_str());
                text("text", id == "volume"    ? "64"
                             : id == "battery" ? "82"
                             : id == "cpu"     ? "7%"
                             : id == "memory"  ? "41%"
                                               : "");
                set("level", Value(id == "battery" ? 0.82 : -1.0));
            }
        }
        bar->show();
        Platform::last->resize(c.width > 0 ? c.width : 1090, c.height, scale);
        pass(300);
        if (c.fit)
        {
            const auto length = bar->get_property("content-length")->to_number().value();
            Platform::last->resize(static_cast<float>(length), c.height, scale);
            std::cout << c.name << " is " << length << " long\n";
            pass(100);
        }
        hover();
        Platform::last->save(prefix + "-" + c.name + ".ppm");
    }
    // The Start menu, with the power list open.
    auto start = make(std::string(rmw::barapp::startMenuSource()));
    auto names = std::make_shared<Model>();
    for (int i = 0; i < 18; ++i)
    {
        names->push_back(Value(Struct{{"id", Value(slint::SharedString("app" + std::to_string(i)))},
                                      {"name", Value(slint::SharedString("App " + std::to_string(i + 1)))},
                                      {"icon", Value(slint::Image())}}));
    }
    Struct words;
    for (const auto& [name, text] :
         std::vector<std::pair<const char*, const char*>>{{"search", "Digite para buscar apps"},
                                                          {"pinned", "Fixados"},
                                                          {"all-apps-button", "Todos os apps"},
                                                          {"lock", "Bloquear"},
                                                          {"sleep", "Suspender"},
                                                          {"sign-out", "Sair"},
                                                          {"restart", "Reiniciar"},
                                                          {"shut-down", "Desligar"}})
    {
        words.set_field(name, Value(slint::SharedString(text)));
    }
    start->set_property("menu-matte", Value(slint::Brush(rgb(0x3B4783))));
    start->set_property("tint", Value(slint::Brush(rgb(mocha.tint, 0.96))));
    start->set_property("foreground", Value(slint::Brush(rgb(mocha.ink))));
    start->set_property("accent", Value(slint::Brush(rgb(mocha.accent))));
    start->set_property("radius", Value(16.0));
    start->set_property("user", Value(slint::SharedString("Ana")));
    start->set_property("words", Value(words));
    start->set_property("pinned", Value(std::shared_ptr<slint::Model<Value>>(names)));
    start->set_property("open", Value(true));
    start->set_property("power-open", Value(true));
    start->show();
    Platform::last->resize(640, 700, scale);
    pass(400);
    Platform::last->save(prefix + "-start.ppm");

    auto panel =
        make(std::string(rmw::barapp::builtinSources()) + std::string(rmw::barapp::trayPanelSource()));
    auto icons = std::make_shared<Model>();
    for (int i = 0; i < 9; ++i)
    {
        slint::SharedPixelBuffer<slint::Rgba8Pixel> picture(20, 20);
        for (auto& pixel : picture)
        {
            pixel = {static_cast<std::uint8_t>(40 * i), 140, static_cast<std::uint8_t>(255 - (20 * i)), 255};
        }
        icons->push_back(Value(Struct{{"id", Value(double(i))},
                                      {"icon", Value(slint::Image(picture))},
                                      {"name", Value(slint::SharedString("App " + std::to_string(i + 1)))}}));
    }
    panel->set_property("menu-matte", Value(slint::Brush(rgb(0x3B4783))));
    panel->set_property("tint", Value(slint::Brush(rgb(diva.tint, 0.97))));
    panel->set_property("foreground", Value(slint::Brush(rgb(diva.ink))));
    panel->set_property("heading", Value(slint::SharedString("Em segundo plano")));
    panel->set_property("icons", Value(std::shared_ptr<slint::Model<Value>>(icons)));
    panel->show();
    Platform::last->resize(static_cast<float>(panel->get_property("want-width")->to_number().value()),
                           static_cast<float>(panel->get_property("want-height")->to_number().value()),
                           scale);
    pass(300);
    hover();
    Platform::last->save(prefix + "-tray.ppm");
    return 0;
}
