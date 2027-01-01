// Draws rmw-bar's look without Windows: the bars, their panels and menus, over a wallpaper made here, with
// sample data. The same sources, the same painting (Surface.cpp, Panel.cpp) as on a PC, for looking while
// drawing.
//
//   barpreview <out-prefix> [scale] [scene...]
//
// Writes <out-prefix>-<scene>.ppm; without scenes, all of them. Build: see README.md.
#define SLINT_FEATURE_INTERPRETER
#include "EmbeddedUi.hpp"
#include "Glass.hpp"
#include "Material.hpp"
#include "Panel.hpp"
#include "Pet.hpp"
#include "Pictures.hpp"
#include "Prints.hpp"
#include "Surface.hpp"
#include "Water.hpp"
#include "WidgetKinds.hpp"

#include <slint-interpreter.h>
#include <slint-platform.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <thread>
#include <tuple>
#include <utility>

namespace
{

using rmw::barapp::PanelFrame;
using rmw::barapp::PanelShape;
using slint::interpreter::Struct;
using slint::interpreter::Value;
using Model = slint::VectorModel<Value>;
using Instance = slint::ComponentHandle<slint::interpreter::ComponentInstance>;

class Adapter : public slint::platform::WindowAdapter
{
public:
    slint::PhysicalSize size() override { return m_size; }
    slint::platform::AbstractRenderer& renderer() override { return m_renderer; }
    void resize(float width, float height, float scale)
    {
        m_size = slint::PhysicalSize({static_cast<std::uint32_t>(std::lround(width * scale)),
                                      static_cast<std::uint32_t>(std::lround(height * scale))});
        window().dispatch_scale_factor_change_event(scale);
        window().dispatch_resize_event(slint::LogicalSize({width, height}));
    }
    void draw(std::span<slint::Rgb8Pixel> pixels, std::size_t stride) { m_renderer.render(pixels, stride); }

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
    std::uint32_t tint, ink, accent, on;
    double opacity;
};

constexpr Look kDiva{0x0B1026, 0xE8FCFF, 0x2CD5C4, 0x04211E, 0.88};
constexpr Look kMocha{0x181825, 0xE4E9FB, 0xF5C2E7, 0x3A1F33, 0.82};
constexpr Look kTokyo{0x24283B, 0xDDE3FB, 0x7AA2F7, 0x10131F, 0.86};
constexpr Look kSakura{0xFFFAF3, 0x453F62, 0xA3506A, 0xFFFAF3, 0.94};

slint::Color rgb(std::uint32_t c, double alpha = 1.0)
{
    return slint::Color::from_argb_uint8(static_cast<std::uint8_t>(alpha * 255),
                                         static_cast<std::uint8_t>(c >> 16U),
                                         static_cast<std::uint8_t>(c >> 8U), static_cast<std::uint8_t>(c));
}

Value text(const std::string& words)
{
    return Value(slint::SharedString(words));
}

Value brush(std::uint32_t c, double alpha = 1.0)
{
    return Value(slint::Brush(rgb(c, alpha)));
}

Value modelOf(std::vector<Value> rows)
{
    return Value(std::shared_ptr<slint::Model<Value>>(std::make_shared<Model>(std::move(rows))));
}

void pass(int ms)
{
    for (int left = ms; left > 0; left -= 16)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        slint::platform::update_timers_and_animations();
    }
}

// The desktop: a sky with hills, so that what is translucent shows it is.
class Canvas
{
public:
    Canvas(int width, int height)
        : m_width(width)
        , m_height(height)
        , m_pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height))
    {
        const auto mix = [](double a, double b, double t) { return a + ((b - a) * t); };
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const double u = static_cast<double>(x) / width;
                const double v = static_cast<double>(y) / height;
                std::array<double, 3> c = {mix(74, 246, v * 0.95), mix(52, 148, v * 0.95), mix(142, 164, v)};
                const double sun = std::hypot((u - 0.7) * width / height, v - 0.42);
                const double glow = std::exp(-sun * sun * 16.0);
                c = {mix(c[0], 255, glow * 0.85), mix(c[1], 214, glow * 0.8), mix(c[2], 170, glow * 0.6)};
                const std::array<std::array<double, 6>, 3> hills = {{{0.62, 0.05, 6.0, 122, 74, 150},
                                                                     {0.74, 0.06, 4.0, 72, 48, 116},
                                                                     {0.86, 0.05, 7.5, 34, 26, 70}}};
                for (std::size_t i = 0; i < hills.size(); ++i)
                {
                    const auto& h = hills[i];
                    const double top = h[0] + (h[1] * std::sin((u * h[2]) + (static_cast<double>(i) * 1.7))) +
                                       (0.018 * std::sin(u * 23.0));
                    if (v > top)
                    {
                        const double shade = std::min(1.0, (v - top) * 5.0);
                        c = {mix(h[3] + 22, h[3], shade), mix(h[4] + 14, h[4], shade),
                             mix(h[5] + 16, h[5], shade)};
                    }
                }
                at(x, y) = c;
            }
        }
    }

    // A picture (PPM) over all of it, its middle when it has other proportions.
    bool paper(const std::string& file)
    {
        std::ifstream in(file, std::ios::binary);
        std::string kind;
        int width = 0;
        int height = 0;
        int most = 0;
        if (!(in >> kind >> width >> height >> most) || kind != "P6" || width <= 0 || height <= 0)
        {
            return false;
        }
        in.get();
        std::vector<char> rgb(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
        in.read(rgb.data(), static_cast<std::streamsize>(rgb.size()));
        const double scale =
            std::min(static_cast<double>(width) / m_width, static_cast<double>(height) / m_height);
        for (int y = 0; y < m_height; ++y)
        {
            for (int x = 0; x < m_width; ++x)
            {
                const double fx =
                    std::clamp(((x + 0.5 - (m_width / 2.0)) * scale) + (width / 2.0) - 0.5, 0.0, width - 1.0);
                const double fy = std::clamp(((y + 0.5 - (m_height / 2.0)) * scale) + (height / 2.0) - 0.5,
                                             0.0, height - 1.0);
                const int x0 = static_cast<int>(fx);
                const int y0 = static_cast<int>(fy);
                const auto pixel = [&](int px, int py, std::size_t c) {
                    const auto i = ((static_cast<std::size_t>(std::min(py, height - 1)) *
                                     static_cast<std::size_t>(width)) +
                                    static_cast<std::size_t>(std::min(px, width - 1))) *
                                   3;
                    return static_cast<double>(static_cast<unsigned char>(rgb[i + c]));
                };
                for (std::size_t c = 0; c < 3; ++c)
                {
                    const double above =
                        pixel(x0, y0, c) + ((pixel(x0 + 1, y0, c) - pixel(x0, y0, c)) * (fx - x0));
                    const double below = pixel(x0, y0 + 1, c) +
                                         ((pixel(x0 + 1, y0 + 1, c) - pixel(x0, y0 + 1, c)) * (fx - x0));
                    at(x, y)[c] = above + ((below - above) * (fy - y0));
                }
            }
        }
        return true;
    }

    std::array<double, 3>& at(int x, int y)
    {
        return m_pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width)) +
                        static_cast<std::size_t>(x)];
    }

    // Premultiplied BGRA over what is there, as Windows puts a layered window.
    void put(std::span<const std::uint32_t> bgra, int width, int height, int left, int top)
    {
        for (int y = std::max(0, -top); y < std::min(height, m_height - top); ++y)
        {
            for (int x = std::max(0, -left); x < std::min(width, m_width - left); ++x)
            {
                const std::uint32_t p = bgra[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                                             static_cast<std::size_t>(x)];
                const double through = 1.0 - ((p >> 24U) / 255.0);
                auto& c = at(left + x, top + y);
                c = {((p >> 16U) & 0xFFU) + (c[0] * through), ((p >> 8U) & 0xFFU) + (c[1] * through),
                     (p & 0xFFU) + (c[2] * through)};
            }
        }
    }

    void save(const std::string& file)
    {
        std::ofstream out(file, std::ios::binary);
        out << "P6\n" << m_width << " " << m_height << "\n255\n";
        for (const auto& c : m_pixels)
        {
            for (const double v : c)
            {
                out.put(static_cast<char>(std::clamp(static_cast<int>(std::lround(v)), 0, 255)));
            }
        }
    }

    [[nodiscard]] int width() const { return m_width; }
    [[nodiscard]] int height() const { return m_height; }

private:
    int m_width;
    int m_height;
    std::vector<std::array<double, 3>> m_pixels;
};

float g_scale = 1.0F;
std::string g_line = "a frase que toca agora"; // of the song

std::uint32_t factor()
{
    return g_scale < 1.75F ? 2 : 1; // as the app: twice the size below 175%
}

int px(double length)
{
    return static_cast<int>(std::lround(length * g_scale));
}

void registerFont() // once for every window, as rmw-bar does
{
    static bool registered = false;
    if (const auto font = rmw::barapp::barFont(); !std::exchange(registered, true))
    {
        if (const auto problem =
                Platform::last->window().window_handle().register_font_from_data(font.data(), font.size()))
        {
            std::cerr << "font: " << std::string(*problem) << "\n";
        }
    }
}

Instance make(const std::string& source)
{
    slint::interpreter::ComponentCompiler compiler;
    const auto definition = compiler.build_from_source(source, "preview.slint");
    for (const auto& d : compiler.diagnostics())
    {
        std::cerr << d.line << ":" << d.column << ": " << std::string(d.message) << "\n";
    }
    if (!definition)
    {
        std::exit(1);
    }
    auto made = definition->create();
    registerFont();
    return made;
}

void set(const Instance& instance, const std::string& name, const Value& value)
{
    if (!instance->set_property(name, value))
    {
        std::cerr << "no such property, or another type: " << name << "\n";
    }
}

double number(const Instance& instance, const char* name)
{
    const auto value = instance->get_property(name);
    return value ? value->to_number().value_or(0.0) : 0.0;
}

// An opaque panel, rounded and with its shadow, its top left corner at `x`, `y` (logical).
void putPanel(Canvas& canvas, Adapter& adapter, double x, double y, double width, double height,
              double radius, double shadow = 0.42, double margin = 22.0, double opacity = 1.0)
{
    PanelFrame frame;
    PanelShape shape{px(margin), radius * g_scale, opacity, shadow};
    frame.resize(static_cast<std::uint32_t>(px(width)), static_cast<std::uint32_t>(px(height)), factor(),
                 shape);
    adapter.draw(frame.drawn(), frame.stride());
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(frame.outerWidth()) * frame.outerHeight());
    frame.composeAll(pixels);
    canvas.put(pixels, static_cast<int>(frame.outerWidth()), static_cast<int>(frame.outerHeight()),
               px(x) - shape.margin, px(y) - shape.margin);
}

// ---- sample data ----------------------------------------------------------------------------------

// An app's own icon: a rounded square in two colors with a drawing on it.
slint::Image appIcon(const std::string& glyph, std::uint32_t from, std::uint32_t to, double side)
{
    static std::map<std::string, slint::Image> made;
    const int pixels = static_cast<int>(std::lround(side * g_scale * factor()));
    const std::string key = glyph + std::to_string(from) + "/" + std::to_string(pixels);
    if (const auto known = made.find(key); known != made.end())
    {
        return known->second;
    }
    auto icon = make(std::string(rmw::barapp::uiSource("popup")) + R"(
export component Sample inherits Window {
    in property <color> from; in property <color> to; in property <string> glyph;
    background: @linear-gradient(145deg, root.from 0%, root.to 100%);
    RmwIcon { name: root.glyph; size: root.width * 0.62; colorize: white; }
})");
    Adapter& adapter = *Platform::last;
    set(icon, "from", brush(from));
    set(icon, "to", brush(to));
    set(icon, "glyph", text(glyph));
    icon->show();
    constexpr int kOver = 4;
    adapter.resize(static_cast<float>(pixels * kOver), static_cast<float>(pixels * kOver), 1.0F);
    std::vector<slint::Rgb8Pixel> drawn(static_cast<std::size_t>(pixels * kOver) *
                                        static_cast<std::size_t>(pixels * kOver));
    adapter.draw(drawn, static_cast<std::size_t>(pixels * kOver));
    slint::SharedPixelBuffer<slint::Rgba8Pixel> out(static_cast<std::uint32_t>(pixels),
                                                    static_cast<std::uint32_t>(pixels));
    for (int y = 0; y < pixels; ++y)
    {
        for (int x = 0; x < pixels; ++x)
        {
            int r = 0;
            int g = 0;
            int b = 0;
            for (int dy = 0; dy < kOver; ++dy)
            {
                for (int dx = 0; dx < kOver; ++dx)
                {
                    const auto& p = drawn[(static_cast<std::size_t>((y * kOver) + dy) *
                                           static_cast<std::size_t>(pixels * kOver)) +
                                          static_cast<std::size_t>((x * kOver) + dx)];
                    r += p.r;
                    g += p.g;
                    b += p.b;
                }
            }
            constexpr int kArea = kOver * kOver;
            const double cover = rmw::barapp::roundedCover(x, y, pixels, pixels, pixels * 0.24);
            out.begin()[(y * pixels) + x] = {
                static_cast<std::uint8_t>(r / kArea), static_cast<std::uint8_t>(g / kArea),
                static_cast<std::uint8_t>(b / kArea), static_cast<std::uint8_t>(std::lround(cover * 255))};
        }
    }
    return made.emplace(key, slint::Image(out)).first->second;
}

struct App
{
    const char* name;
    const char* glyph;
    std::uint32_t from, to;
};
constexpr std::array<App, 12> kApps = {{{"Terminal", "term", 0x3A3F4B, 0x14161C},
                                        {"Navegador", "web", 0x46A6FF, 0x1C5BE0},
                                        {"Arquivos", "files", 0xFFCF5C, 0xF29A1F},
                                        {"Editor", "code", 0x4FC3F7, 0x0277BD},
                                        {"Spotify", "music", 0x35E07A, 0x118C45},
                                        {"Fotos", "photo", 0xFF8AC4, 0xC2408F},
                                        {"Discord", "chat", 0x7C8CFF, 0x4A54D8},
                                        {"Calendário", "calendar", 0xFF7B6B, 0xD5402F},
                                        {"Notas", "note", 0xFFE27A, 0xE8B11E},
                                        {"Jogos", "game", 0x9B7BFF, 0x5B34D6},
                                        {"E-mail", "mail", 0x5CC8FF, 0x1F7FD0},
                                        {"Pintura", "paint", 0xFFB26B, 0xE0662F}}};

rmw::barapp::SmallPicture smallOf(Canvas& canvas)
{
    rmw::barapp::SmallPicture small;
    constexpr int kStep = 8;
    small.width = canvas.width() / kStep;
    small.height = canvas.height() / kStep;
    for (int y = 0; y < small.height; ++y)
    {
        for (int x = 0; x < small.width; ++x)
        {
            for (const double c : canvas.at((x * kStep) + (kStep / 2), (y * kStep) + (kStep / 2)))
            {
                small.rgb.push_back(static_cast<std::uint8_t>(std::clamp(c, 0.0, 255.0)));
            }
        }
    }
    return small;
}

// ---- bars -------------------------------------------------------------------------------------------

struct BarCase
{
    std::string name;
    rmw::domain::BarPosition position;
    double length; // 0: as long as what it shows
    double thickness, radius, margin;
    Look look;
    std::vector<std::string> left, center, right;
    bool lines = false; // our line icons, the one in front on the accent
    std::optional<rmw::barapp::Material> material = std::nullopt;
};

using enum rmw::domain::BarPosition;

const std::vector<BarCase>& barCases()
{
    static const std::vector<BarCase> cases = {
        {"windows",
         Bottom,
         -1,
         48,
         0,
         0,
         kDiva,
         {},
         {"start", "windows"},
         {"tray", "network", "volume", "battery", "clock"}},
        {"dock",
         Bottom,
         0,
         60,
         20,
         12,
         kMocha,
         {},
         {"start", "dock", "separator", "tray", "volume", "clock"},
         {}},
        {"island",
         Top,
         0,
         40,
         20,
         10,
         kTokyo,
         {},
         {"start", "windows", "separator", "media", "volume", "network", "battery", "clock"},
         {}},
        {"status",
         Top,
         -1,
         32,
         0,
         0,
         kSakura,
         {"start", "desktops", "windows"},
         {"clock"},
         {"cpu", "memory", "network", "volume", "battery", "tray"},
         true},
        {"side",
         Left,
         -1,
         54,
         0,
         0,
         kDiva,
         {"start", "desktops", "windows"},
         {},
         {"tray", "volume", "network", "battery", "clock"}},
    };
    return cases;
}

struct DrawnBar
{
    Instance instance;
    Adapter* adapter;
    std::map<std::string, std::string, std::less<>> prefix; // widget -> slot
};

DrawnBar makeBar(const BarCase& c, int front)
{
    rmw::domain::BarConfig config;
    config.position = c.position;
    config.thickness = static_cast<std::uint32_t>(c.thickness);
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
    const auto generated =
        rmw::bar::generateBarSource(config, rmw::barapp::builtinKinds(), rmw::barapp::builtinSources());
    DrawnBar bar{make(generated.source), Platform::last, {}};
    set(bar.instance, "bar-background", brush(c.look.tint, c.material ? 0.0 : c.look.opacity));
    set(bar.instance, "bar-foreground", brush(c.look.ink));
    set(bar.instance, "bar-accent", brush(c.look.accent));
    set(bar.instance, "bar-on", brush(c.look.on));
    set(bar.instance, "bar-radius", Value(c.radius));
    const double tile = std::clamp(c.thickness - 10.0, 20.0, 40.0);
    const double drawn = tile * (tile < 26.0 ? 0.78 : 0.66);
    for (const auto& slot : generated.slots)
    {
        const std::string id(slot.kind->id);
        bar.prefix[id] = slot.prefix;
        const auto put = [&](const char* name, const Value& value) {
            set(bar.instance, slot.prefix + "-" + name, value);
        };
        if (id == "windows" || id == "dock")
        {
            const bool dock = id == "dock";
            std::vector<Value> rows;
            for (int i = 0; i < (dock ? 6 : upright ? 4 : 5); ++i)
            {
                const App& app = kApps[static_cast<std::size_t>(i)];
                Struct item{
                    {"id", Value(double(i))},
                    {"name", text(app.name)},
                    {"line", text(c.lines ? app.glyph : "")},
                    {"icon", Value(c.lines ? slint::Image() : appIcon(app.glyph, app.from, app.to, drawn))},
                    {"mask", Value(false)},
                    {"attention", Value(false)},
                    {"active", Value(i == front)}};
                if (dock)
                {
                    item.set_field("running", Value(i < 4));
                    item.set_field("count", Value(i == 2 ? 2.0 : 1.0));
                }
                rows.emplace_back(item);
            }
            put(dock ? "apps" : "windows", modelOf(std::move(rows)));
            put("current", Value(double(front)));
            put("labels", Value(!dock));
            put("filled", Value(c.lines));
        }
        else if (id == "desktops")
        {
            std::vector<Value> rows;
            for (int i = 0; i < 4; ++i)
            {
                rows.emplace_back(Struct{{"index", Value(double(i))}, {"active", Value(i == 1)}});
            }
            put("desktops", modelOf(std::move(rows)));
        }
        else if (id == "clock")
        {
            put("text", text("23:47"));
            put("date", text(c.thickness > 38 ? "qui, 31 dez" : "31 dez"));
            put("parts", modelOf({text("23"), text("47")}));
        }
        else if (id == "media")
        {
            put("title", text("Chuva em Shibuya"));
            put("shown", Value(true));
            put("playing", Value(true));
            put("progress", Value(0.6));
        }
        else if (id == "tray")
        {
            put("hidden-count", Value(3.0));
            put("arrow", text(c.position == Top ? "down" : upright ? "right" : "up"));
        }
        else if (id != "start" && id != "separator")
        {
            put("show-text", Value(id == "cpu" || id == "memory")); // the others are read off their drawing
            put("shown", Value(true));
            put("line", text(id == "network" ? "wifi" : id));
            put("text", text(id == "cpu" ? "7%" : id == "memory" ? "41%" : ""));
            put("level", Value(id == "battery" ? 0.82 : -1.0));
        }
    }
    bar.instance->show();
    return bar;
}

struct Placed
{
    double x = 0, y = 0, width = 0, height = 0;
};

// Where the bar is on the canvas (logical), drawn as rmw-bar draws it.
Placed putBar(Canvas& canvas, const BarCase& c, DrawnBar& bar,
              const std::function<void(DrawnBar&)>& before = {})
{
    const bool upright = c.position == Left;
    const double screenWidth = canvas.width() / static_cast<double>(g_scale);
    const double screenHeight = canvas.height() / static_cast<double>(g_scale);
    const auto drawnScale = static_cast<float>(g_scale * static_cast<float>(factor()));
    double length = c.length < 0 ? (upright ? screenHeight : screenWidth) : c.length;
    if (length == 0)
    {
        bar.adapter->resize(1200, static_cast<float>(c.thickness), drawnScale);
        pass(48);
        // Whole pixels, as a real window has: at 150% the last column stayed unpainted.
        length = std::ceil(number(bar.instance, "content-length") * g_scale) / g_scale;
    }
    Placed at;
    at.width = upright ? c.thickness : length;
    at.height = upright ? length : c.thickness;
    at.x = upright ? c.margin : (screenWidth - length) / 2;
    at.y = c.position == Bottom ? screenHeight - c.margin - c.thickness : upright ? 0 : c.margin;
    bar.adapter->resize(static_cast<float>(at.width), static_cast<float>(at.height), drawnScale);
    pass(48);
    if (before)
    {
        before(bar);
    }
    rmw::barapp::Surface surface;
    surface.resize(static_cast<std::uint32_t>(px(at.width)), static_cast<std::uint32_t>(px(at.height)),
                   factor());
    surface.paint(
        [&](std::span<slint::Rgb8Pixel> buffer, std::size_t stride) { bar.adapter->draw(buffer, stride); },
        true, [&](bool white) { set(bar.instance, "bar-matte", brush(white ? 0xFFFFFF : 0)); });
    if (!c.material)
    {
        canvas.put(surface.pixels(), static_cast<int>(surface.width()), static_cast<int>(surface.height()),
                   px(at.x), px(at.y));
        return at;
    }
    // As BarWindow puts it over its ground (Backdrop::groundPixels).
    const int w = static_cast<int>(surface.width());
    const int h = static_cast<int>(surface.height());
    const rmw::barapp::GlassPicture glass(smallOf(canvas), 5.0);
    const rmw::barapp::GlassRect part{static_cast<double>(px(at.x)) / canvas.width(),
                                      static_cast<double>(px(at.y)) / canvas.height(),
                                      static_cast<double>(px(at.x) + w) / canvas.width(),
                                      static_cast<double>(px(at.y) + h) / canvas.height()};
    auto rgb = glass.through(part, w, h);
    const rmw::domain::Color tint{static_cast<std::uint8_t>(c.look.tint >> 16U),
                                  static_cast<std::uint8_t>(c.look.tint >> 8U),
                                  static_cast<std::uint8_t>(c.look.tint), 255};
    const rmw::domain::Color ink{static_cast<std::uint8_t>(c.look.ink >> 16U),
                                 static_cast<std::uint8_t>(c.look.ink >> 8U),
                                 static_cast<std::uint8_t>(c.look.ink), 255};
    const double share =
        *c.material == rmw::barapp::Material::Crystal ? rmw::barapp::kCrystalShare : c.look.opacity;
    const auto behind = glass.mean(part);
    rmw::barapp::lay(
        rgb, w, h,
        rmw::barapp::readable({*c.material, tint, share, c.radius * g_scale, g_scale}, behind, ink), behind);
    std::vector<std::uint32_t> ground;
    for (std::size_t i = 0; i + 2 < rgb.size(); i += 3)
    {
        const auto channel = [&](std::size_t k) {
            return static_cast<std::uint32_t>(std::clamp(rgb[i + k] + 0.5F, 0.0F, 255.0F));
        };
        ground.push_back(0xFF000000U | (channel(0) << 16U) | (channel(1) << 8U) | channel(2));
    }
    const auto shown = rmw::barapp::overGlass(surface.pixels(), ground, surface.width(), surface.height(),
                                              c.radius * g_scale);
    canvas.put(shown, w, h, px(at.x), px(at.y));
    return at;
}

const BarCase& caseOf(const std::string& name)
{
    return *std::ranges::find(barCases(), name, &BarCase::name);
}

// ---- panels -----------------------------------------------------------------------------------------

void drawStart(Canvas& canvas, const Look& look, double x, double y, bool power)
{
    auto start = make(std::string(rmw::barapp::startMenuSource()));
    Adapter& adapter = *Platform::last;
    std::vector<Value> names;
    for (std::size_t i = 0; i < 18; ++i)
    {
        const App& app = kApps[i % kApps.size()];
        names.emplace_back(Struct{{"id", text("app" + std::to_string(i))},
                                  {"name", text(app.name)},
                                  {"icon", Value(appIcon(app.glyph, app.from, app.to, 32))}});
    }
    Struct words;
    for (const auto& [name, word] :
         std::vector<std::pair<const char*, const char*>>{{"search", "Digite para buscar apps"},
                                                          {"pinned", "Fixados"},
                                                          {"all-apps-button", "Todos os apps \u203A"},
                                                          {"lock", "Bloquear"},
                                                          {"sleep", "Suspender"},
                                                          {"sign-out", "Sair"},
                                                          {"restart", "Reiniciar"},
                                                          {"shut-down", "Desligar"}})
    {
        words.set_field(name, text(word));
    }
    set(start, "tint", brush(look.tint));
    set(start, "foreground", brush(look.ink));
    set(start, "accent", brush(look.accent));
    set(start, "radius", Value(16.0));
    set(start, "user", text("Ana"));
    set(start, "words", Value(words));
    set(start, "pinned", modelOf(std::move(names)));
    set(start, "power-open", Value(power));
    start->show();
    adapter.resize(640, 700, g_scale * static_cast<float>(factor()));
    pass(48);
    putPanel(canvas, adapter, x, y, 640, 700, 16);
}

void drawTray(Canvas& canvas, const Look& look, double middle, double bottom)
{
    auto panel = make(std::string(rmw::barapp::trayPanelSource()));
    Adapter& adapter = *Platform::last;
    std::vector<Value> icons;
    for (std::size_t i = 0; i < 9; ++i)
    {
        const App& app = kApps[(i + 3) % kApps.size()];
        icons.emplace_back(Struct{{"id", Value(double(i))},
                                  {"icon", Value(appIcon(app.glyph, app.from, app.to, 16))},
                                  {"name", text(app.name)}});
    }
    set(panel, "tint", brush(look.tint));
    set(panel, "foreground", brush(look.ink));
    set(panel, "heading", text("Em segundo plano"));
    set(panel, "icons", modelOf(std::move(icons)));
    panel->show();
    const double width = number(panel, "want-width");
    const double height = number(panel, "want-height");
    adapter.resize(static_cast<float>(width), static_cast<float>(height),
                   g_scale * static_cast<float>(factor()));
    pass(48);
    putPanel(canvas, adapter, middle - (width / 2), bottom - height, width, height, 14);
}

// ---- the panels of the network, the volume, the battery and the clock ---------------------------------

constexpr Look kLime{0x10140C, 0xF1F7E6, 0xB6F23C, 0x141A06, 0.9};
constexpr Look kSnow{0xF6F5FA, 0x1B1B1F, 0x3257D6, 0xFFFFFF, 0.94};

// What a panel opened from a bar at the bottom looks like, its middle at `middle`.
void putOpened(Canvas& canvas, const Instance& panel, Adapter& adapter, double middle, double bottom)
{
    panel->show();
    // Rows are made when somebody walks through them; what they ask for is known the next time around.
    for (int i = 0; i < 3; ++i)
    {
        const auto width = static_cast<float>(number(panel, "want-width"));
        const auto height = static_cast<float>(number(panel, "want-height"));
        adapter.resize(width, height, g_scale * static_cast<float>(factor()));
        adapter.window().dispatch_pointer_move_event(slint::LogicalPosition({1.0F, 1.0F}));
        pass(32);
    }
    pass(200);
    const double width = number(panel, "want-width");
    const double height = number(panel, "want-height");
    putPanel(canvas, adapter, middle - (width / 2), bottom - height, width, height, 16);
}

void wearLook(const Instance& panel, const Look& look)
{
    set(panel, "tint", brush(look.tint));
    set(panel, "foreground", brush(look.ink));
    set(panel, "accent", brush(look.accent));
    set(panel, "on", brush(look.on));
}

struct ControlCase
{
    std::string section;
    bool wifi = true; // there is a card
    bool wifiOn = true;
    bool laptop = true;
    std::string words; // in place of the list
    std::string button;
    std::string chosen;
    std::string secret;
    std::string trouble;
    bool many = false;
    double room = 1000;
    bool sound = true;
};

void drawControl(Canvas& canvas, const Look& look, double middle, double bottom, const ControlCase& c)
{
    auto panel = make(std::string(rmw::barapp::uiSource("control")));
    Adapter& adapter = *Platform::last;
    wearLook(panel, look);
    set(panel, "room", Value(c.room));
    set(panel, "words",
        Value(Struct{{"connect", text("Conectar")},
                     {"disconnect", text("Desconectar")},
                     {"forget", text("Esquecer")},
                     {"cancel", text("Cancelar")},
                     {"password", text("Senha da rede")},
                     {"show", text("Mostrar a senha")},
                     {"hide", text("Esconder a senha")},
                     {"bluetooth", text("Bluetooth")},
                     {"devices", text("Aparelhos Bluetooth")},
                     {"airplane", text("Modo avi\u00E3o")},
                     {"sound", text("Som")},
                     {"light", text("Brilho da tela")},
                     {"battery", text("Bateria")},
                     {"outputs", text("Onde o som sai")},
                     {"apps", text("Cada app")},
                     {"mute", text("Calar")},
                     {"network-page", text("Mais op\u00E7\u00F5es de rede")},
                     {"sound-page", text("Mais op\u00E7\u00F5es de som")},
                     {"power-page", text("Energia e modos do Windows")},
                     {"notifications", text("Notifica\u00E7\u00F5es do Windows")}}));
    set(panel, "section", text(c.section));
    set(panel, "has-wifi", Value(c.wifi));
    set(panel, "wifi-on", Value(c.wifiOn));
    set(panel, "net-title", text(c.wifi ? "Wi-Fi" : "Internet"));
    set(panel, "net-sign", text(c.wifi ? c.wifiOn ? "wifi" : "offline" : "wired"));
    set(panel, "net-lit", Value(!c.wifi || c.wifiOn));
    set(panel, "net-note",
        text(!c.wifi            ? "Conectado pelo cabo"
             : !c.wifiOn        ? "Desligado"
             : !c.words.empty() ? "Conectado"
                                : "Casa da Ana"));
    set(panel, "net-words", text(c.words));
    set(panel, "net-button", text(c.button));
    std::vector<Value> rows;
    if (c.wifi && c.wifiOn && c.words.empty())
    {
        struct Around
        {
            const char* name;
            const char* note;
            int bars;
            bool locked, saved, joined;
        };
        std::vector<Around> around = {{"Casa da Ana", "Conectada", 2, true, true, true},
                                      {"Vizinho do 42", "", 2, true, false, false},
                                      {"Padaria", "Aberta", 1, false, false, false},
                                      {"Escrit\u00F3rio", "Salva", 1, true, true, false}};
        if (c.many)
        {
            around.insert(around.end(),
                          {{"Uma rede com um nome comprido que n\u00E3o cabe", "", 1, true, false, false},
                           {"\u30AB\u30D5\u30A7", "", 0, true, false, false},
                           {"Biblioteca", "Aberta", 0, false, false, false},
                           {"TV da sala", "", 0, true, false, false}});
        }
        for (const Around& a : around)
        {
            const bool open = c.chosen == a.name;
            rows.emplace_back(Struct{{"name", text(a.name)},
                                     {"note", text(open && c.trouble == "..." ? "Conectando" : a.note)},
                                     {"bars", Value(static_cast<double>(a.bars))},
                                     {"locked", Value(a.locked)},
                                     {"saved", Value(a.saved)},
                                     {"joined", Value(a.joined)},
                                     {"busy", Value(open && c.trouble == "...")},
                                     {"asks", Value(open && a.locked && !a.saved)}});
        }
    }
    set(panel, "networks", modelOf(std::move(rows)));
    set(panel, "chosen", text(c.chosen));
    set(panel, "secret", text(c.secret));
    set(panel, "trouble", text(c.trouble == "..." ? "" : c.trouble));
    set(panel, "has-bluetooth", Value(c.laptop));
    set(panel, "bluetooth-on", Value(true));
    set(panel, "bluetooth-note", text("Ligado"));
    set(panel, "has-airplane", Value(c.laptop));
    set(panel, "airplane-note", text("Desligado"));
    set(panel, "has-sound", Value(c.sound));
    set(panel, "sound-note", text("Nenhuma sa\u00EDda de som"));
    set(panel, "level", Value(0.62));
    std::vector<Value> outputs;
    std::vector<Value> apps;
    if (c.sound)
    {
        for (const auto& [name, sign, current] :
             {std::tuple{"Alto-falantes", "volume", true}, std::tuple{"Fone da Ana", "headphones", false},
              std::tuple{"Monitor LG", "monitor", false}})
        {
            outputs.emplace_back(
                Struct{{"name", text(name)}, {"sign", text(sign)}, {"current", Value(current)}});
        }
        for (std::size_t i = 0; i < 3; ++i)
        {
            const App& app = kApps[(i + 2) % kApps.size()];
            apps.emplace_back(Struct{{"name", text(app.name)},
                                     {"picture", Value(appIcon(app.glyph, app.from, app.to, 22))},
                                     {"has-picture", Value(true)},
                                     {"level", Value(0.9 - (0.3 * static_cast<double>(i)))},
                                     {"muted", Value(i == 2)}});
        }
    }
    set(panel, "outputs", modelOf(std::move(outputs)));
    set(panel, "apps", modelOf(std::move(apps)));
    set(panel, "has-light", Value(c.laptop));
    set(panel, "brightness", Value(0.7));
    set(panel, "has-battery", Value(c.laptop));
    set(panel, "charge", Value(0.64));
    set(panel, "battery-note", text("64%, d\u00E1 para umas 4 horas"));
    set(panel, "battery-words", text("A economia de energia est\u00E1 desligada."));
    putOpened(canvas, panel, adapter, middle, bottom);
}

void drawCalendar(Canvas& canvas, const Look& look, double middle, double bottom, bool away, bool agenda)
{
    auto panel = make(std::string(rmw::barapp::uiSource("calendar")));
    Adapter& adapter = *Platform::last;
    wearLook(panel, look);
    set(panel, "number", text("31"));
    set(panel, "weekday", text("Quinta-feira"));
    set(panel, "date", text("dezembro de 2026"));
    set(panel, "month", text(away ? "Fevereiro de 2027" : "Dezembro de 2026"));
    set(panel, "away", Value(away));
    std::vector<Value> letters;
    for (const char* letter : {"D", "S", "T", "Q", "Q", "S", "S"})
    {
        letters.emplace_back(text(letter));
    }
    set(panel, "letters", modelOf(std::move(letters)));
    std::vector<Value> days;
    const int lead = away ? 1 : 2;
    const int length = away ? 28 : 31;
    const int before = away ? 31 : 30;
    for (int i = 0; i < 42; ++i)
    {
        const int day = i - lead + 1;
        const bool faint = day < 1 || day > length;
        days.emplace_back(Struct{{"day", Value(static_cast<double>(day < 1        ? before + day
                                                                   : day > length ? day - length
                                                                                  : day))},
                                 {"today", Value(!away && day == 31)},
                                 {"faint", Value(faint)},
                                 {"rest", Value(i % 7 == 0 || i % 7 == 6)},
                                 {"marked", Value(!faint && (day == 25 || (!away && day == 31)))}});
    }
    set(panel, "days", modelOf(std::move(days)));
    set(panel, "agenda-title", text("Para lembrar"));
    std::vector<Value> rows;
    if (agenda)
    {
        for (const auto& [words, note, task, done] :
             {std::tuple{"Viagem para a praia", "em duas semanas", false, false},
              std::tuple{"Comprar p\u00E3o", "", true, false},
              std::tuple{"Ligar para a v\u00F3 e contar da viagem inteira", "", true, true}})
        {
            rows.emplace_back(Struct{
                {"words", text(words)}, {"note", text(note)}, {"task", Value(task)}, {"done", Value(done)}});
        }
    }
    set(panel, "agenda", modelOf(std::move(rows)));
    set(panel, "today-words", text("Hoje"));
    set(panel, "notifications", text("Notifica\u00E7\u00F5es do Windows"));
    putOpened(canvas, panel, adapter, middle, bottom);
}

Value portrait(std::string_view kind, std::string_view coat, double length)
{
    const auto picture =
        rmw::barapp::petPortrait(kind, coat, static_cast<int>(std::lround(length * g_scale * factor())));
    slint::SharedPixelBuffer<slint::Rgba8Pixel> out(static_cast<std::uint32_t>(picture.width),
                                                    static_cast<std::uint32_t>(picture.height));
    std::memcpy(out.begin(), picture.rgba.data(), picture.rgba.size());
    return Value(slint::Image(out));
}

void drawCustomize(Canvas& canvas, const Look& look, double middle, double bottom, int tab)
{
    auto panel = make(std::string(rmw::barapp::uiSource("customize")));
    Adapter& adapter = *Platform::last;
    const auto piece = [](const char* id, const char* name, const char* icon, bool there) {
        return Value(
            Struct{{"id", text(id)}, {"name", text(name)}, {"icon", text(icon)}, {"there", Value(there)}});
    };
    Struct words;
    for (const auto& [name, word] : std::vector<std::pair<const char*, const char*>>{
             {"done", "Pronto"},
             {"undo", "Desfazer"},
             {"pieces", "Peças"},
             {"style", "Estilo"},
             {"colors", "Cores"},
             {"place", "Lugar"},
             {"desk", "Área de trabalho"},
             {"friends", "Pet e ilha"},
             {"pieces-hint", "Arraste até a barra. Para tirar, puxe a peça para fora dela."},
             {"desk-hint", "Um clique põe o widget na tela. Depois é só arrastar."},
             {"thickness", "Tamanho"},
             {"corners", "Cantos"},
             {"margin", "Espaço em volta"},
             {"clear", "Transparência"},
             {"ground", "Fundo da barra"},
             {"letters", "Letras e ícones"},
             {"line-icons", "Ícones desenhados"},
             {"line-icons-note", "Todos na cor da barra"},
             {"names", "Nome do app na frente"},
             {"names-note", "Ao lado do ícone"},
             {"reserve", "Janelas param na barra"},
             {"reserve-note", "Maximizadas, não passam por baixo"},
             {"hide", "Esconder sozinha"},
             {"hide-note", "Volta quando o mouse chega na borda"},
             {"fit", "Só do tamanho dela"},
             {"fit-note", "Em vez de ir de ponta a ponta"},
             {"pet", "Pet"},
             {"no-pet", "Nenhum"},
             {"island", "Ilha no topo da tela"},
             {"island-note", "Música, volume e tarefas sob o mouse"},
             {"simple", "Gato simples"},
             {"simple-note", "Em pixels grandes, como nos jogos antigos"}})
    {
        words.set_field(name, text(word));
    }
    set(panel, "words", Value(words));
    set(panel, "tint", brush(look.tint));
    set(panel, "foreground", brush(look.ink));
    set(panel, "accent", brush(look.accent));
    set(panel, "on", brush(look.on));
    set(panel, "tab", Value(double(tab)));
    set(panel, "can-undo", Value(true));
    set(panel, "pieces",
        modelOf({piece("start", "Iniciar", "eye", true), piece("dock", "Apps", "layers", true),
                 piece("clock", "Hora", "clock", true), piece("tray", "Bandeja", "up", true),
                 piece("volume", "Volume", "volume", true), piece("network", "Rede", "wifi", true),
                 piece("battery", "Bateria", "battery", false), piece("media", "Música", "music", false),
                 piece("desktops", "Áreas", "grip", false), piece("cpu", "Processador", "cpu", false),
                 piece("memory", "Memória", "memory", false), piece("notifications", "Avisos", "bell", false),
                 piece("separator", "Linha", "line", true), piece("spacer", "Espaço", "space", false)}));
    set(panel, "styles",
        modelOf({piece("windows", "Windows", "", false), piece("dock", "Dock", "", true),
                 piece("island", "Ilha", "", false), piece("status", "Fininha", "", false),
                 piece("side", "Lateral", "", false)}));
    set(panel, "desk",
        modelOf({piece("clock", "Relógio", "clock", true), piece("calendar", "Calendário", "calendar", false),
                 piece("music", "Música", "music", true), piece("photos", "Fotos", "photo", false),
                 piece("weather", "Clima", "partly", false),
                 piece("countdown", "Contagem", "countdown", false),
                 piece("habits", "Hábitos", "heart", false), piece("tasks", "Tarefas", "tasks", false),
                 piece("water", "Água", "drop", false), piece("moon", "Lua", "moon", false),
                 piece("system", "Computador", "cpu", false), piece("note", "Recado", "note", false),
                 piece("eyes", "Olhinhos", "eye", false)}));
    set(panel, "thickness", Value(0.5));
    set(panel, "corners", Value(0.7));
    set(panel, "margin", Value(0.3));
    set(panel, "clear", Value(0.2));
    const auto swatch = [](const char* id, std::uint32_t color) {
        return Value(Struct{{"id", text(id)}, {"name", text(id)}, {"color", Value(rgb(color))}});
    };
    set(panel, "grounds",
        modelOf({swatch("", look.tint), swatch("a", 0x181825), swatch("b", 0xF5C2E7), swatch("c", 0xCBA6F7),
                 swatch("d", 0x94E2D5), swatch("e", 0xFAB387), swatch("f", 0x4A348E), swatch("g", 0xB56A9A),
                 swatch("h", 0xF2C9A2), swatch("i", 0x000000), swatch("j", 0xFFFFFF)}));
    set(panel, "letters",
        modelOf({swatch("", look.tint), swatch("i", 0x000000), swatch("j", 0xFFFFFF), swatch("b", 0xF5C2E7),
                 swatch("d", 0x94E2D5)}));
    set(panel, "ground", text("a"));
    set(panel, "letter", text("j"));
    set(panel, "edge", text("bottom"));
    set(panel, "reserve", Value(true));
    set(panel, "fits", Value(true));
    set(panel, "names", Value(false));
    set(panel, "island", Value(true));
    set(panel, "pets",
        modelOf({piece("", "Nenhum", "", false), piece("cat:orange", "Laranja", "", true),
                 piece("cat:black", "Preto", "", false), piece("cat:white", "Branco", "", false),
                 piece("cat:gray", "Cinza", "", false), piece("cat:siamese", "Siamês", "", false),
                 piece("cat:calico", "Tricolor", "", false), piece("cat:tuxedo", "Fraque", "", false),
                 piece("cat:tabby", "Rajado", "", false), piece("eyes", "Olhinhos", "", false)}));
    std::vector<Value> portraits = {Value(slint::Image())};
    for (const std::string_view coat : rmw::domain::petCoats())
    {
        portraits.push_back(portrait("cat", coat, 56.0));
    }
    portraits.push_back(portrait("eyes", "", 56.0));
    set(panel, "pet-pictures", modelOf(std::move(portraits)));
    panel->show();
    const double width = number(panel, "want-width");
    const double height = number(panel, "want-height");
    adapter.resize(static_cast<float>(width), static_cast<float>(height),
                   g_scale * static_cast<float>(factor()));
    pass(400);
    putPanel(canvas, adapter, middle - (width / 2), bottom - height, width, height, 22);
}

struct Row
{
    const char* id;
    const char* label;
    const char* icon;
    bool heading = false;
    bool danger = false;
    bool checked = false;
};

void drawPopup(Canvas& canvas, const Look& look, double x, double bottom, const std::vector<Row>& rows,
               int current)
{
    auto menu = make(std::string(rmw::barapp::uiSource("popup")));
    Adapter& adapter = *Platform::last;
    std::vector<Value> items;
    for (const Row& row : rows)
    {
        items.emplace_back(Struct{{"id", text(row.id)},
                                  {"label", text(row.label)},
                                  {"icon", text(row.icon)},
                                  {"checked", Value(row.checked)},
                                  {"danger", Value(row.danger)},
                                  {"heading", Value(row.heading)}});
    }
    set(menu, "tint", brush(look.tint));
    set(menu, "foreground", brush(look.ink));
    set(menu, "accent", brush(look.accent));
    set(menu, "items", modelOf(std::move(items)));
    set(menu, "current", Value(double(current)));
    menu->show();
    const double width = number(menu, "want-width");
    const double height = number(menu, "want-height");
    adapter.resize(static_cast<float>(width), static_cast<float>(height),
                   g_scale * static_cast<float>(factor()));
    pass(48);
    putPanel(canvas, adapter, x, bottom - height, width, height, 13);
}

void drawTip(Canvas& canvas, const Look& look, double middle, double bottom, const std::string& words)
{
    auto tip = make(std::string(rmw::barapp::uiSource("tip")));
    Adapter& adapter = *Platform::last;
    set(tip, "tint", brush(look.tint));
    set(tip, "foreground", brush(look.ink));
    set(tip, "text", text(words));
    tip->show();
    const double width = number(tip, "want-width");
    const double height = number(tip, "want-height");
    adapter.resize(static_cast<float>(width), static_cast<float>(height),
                   g_scale * static_cast<float>(factor()));
    pass(50);
    putPanel(canvas, adapter, middle - (width / 2), bottom - height, width, height, 9, 0.30, 10);
}

// ---- the desktop --------------------------------------------------------------------------------------

struct Desk
{
    const char* kind;
    int size;
    double x, y;
    std::string style = "glass";
    std::string face;
};

slint::Image roundPicture(int width, int height, double radius, std::uint32_t from, std::uint32_t to)
{
    slint::SharedPixelBuffer<slint::Rgba8Pixel> out(static_cast<std::uint32_t>(width),
                                                    static_cast<std::uint32_t>(height));
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x)
        {
            const double t = ((static_cast<double>(x) / width) + (static_cast<double>(y) / height)) / 2.0;
            const double wave = 0.5 + (0.5 * std::sin((t * 9.0) + (std::sin(x * 0.02) * 1.5)));
            const auto channel = [&](unsigned shift) {
                const double a = (from >> shift) & 0xFFU;
                const double b = (to >> shift) & 0xFFU;
                return static_cast<std::uint8_t>(a +
                                                 ((b - a) * std::clamp((t * 0.7) + (wave * 0.3), 0.0, 1.0)));
            };
            out.begin()[(y * width) + x] = {
                channel(16), channel(8), channel(0),
                static_cast<std::uint8_t>(
                    std::lround(rmw::barapp::roundedCover(x, y, width, height, radius) * 255))};
        }
    }
    return slint::Image(out);
}

// A photo to print: the sea in the evening, or hills by day.
rmw::providers::IconPixels landscape(int side, bool hills)
{
    rmw::providers::IconPixels out{side, side, {}};
    out.rgba.reserve(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * 4);
    for (int y = 0; y < side; ++y)
    {
        for (int x = 0; x < side; ++x)
        {
            const double u = static_cast<double>(x) / side;
            const double v = static_cast<double>(y) / side;
            std::array<double, 3> tone{};
            const auto mix = [](const std::array<double, 3>& a, const std::array<double, 3>& b, double t) {
                return std::array{a[0] + ((b[0] - a[0]) * t), a[1] + ((b[1] - a[1]) * t),
                                  a[2] + ((b[2] - a[2]) * t)};
            };
            if (hills)
            {
                tone = mix({120, 186, 232}, {226, 240, 246}, std::min(1.0, v * 1.7));
                const double far = 0.52 + (0.06 * std::sin((u * 7) + 1)) + (0.03 * std::sin(u * 17));
                const double near = 0.70 + (0.07 * std::sin((u * 5) + 3));
                tone = v > near  ? mix({92, 148, 88}, {54, 104, 66}, (v - near) * 3)
                       : v > far ? std::array{132.0, 176.0, 150.0}
                                 : tone;
            }
            else
            {
                tone = mix({88, 74, 150}, {252, 168, 120}, std::min(1.0, v * 1.75));
                const double sun = std::hypot(u - 0.62, v - 0.44);
                tone = mix(tone, {255, 232, 180}, std::clamp((0.10 - sun) * 60, 0.0, 1.0));
                if (v > 0.56)
                {
                    tone = mix({232, 140, 120}, {52, 48, 104}, (v - 0.56) * 2.3);
                    const double glint =
                        std::exp(-std::pow((u - 0.62) * 7, 2)) * (0.5 + (0.5 * std::sin(v * 160)));
                    tone = mix(tone, {255, 220, 170}, glint * 0.7);
                }
            }
            for (const double c : tone)
            {
                out.rgba.push_back(static_cast<std::uint8_t>(std::clamp(c, 0.0, 255.0)));
            }
            out.rgba.push_back(255);
        }
    }
    return out;
}

void drawDesk(Canvas& canvas, const Desk& desk, const Look& look, const rmw::barapp::GlassPicture& glass)
{
    static const auto definition = [] {
        slint::interpreter::ComponentCompiler compiler;
        auto made = compiler.build_from_source(rmw::barapp::uiSource("desk"), "desk.slint");
        for (const auto& d : compiler.diagnostics())
        {
            std::cerr << d.line << ":" << d.column << ": " << std::string(d.message) << "\n";
        }
        return made;
    }();
    if (!definition)
    {
        std::exit(1);
    }
    auto card = definition->create();
    registerFont();
    Adapter& adapter = *Platform::last;
    const double width = desk.size == 0 ? 156 : 328;
    const double height = desk.size == 2 ? 328 : 156;
    const bool clear = desk.style == "clear";
    const auto plainColor = [](std::uint32_t c) {
        return rmw::domain::Color{static_cast<std::uint8_t>(c >> 16U), static_cast<std::uint8_t>(c >> 8U),
                                  static_cast<std::uint8_t>(c), 255};
    };
    const auto drawn = static_cast<float>(g_scale * static_cast<float>(factor()));
    const rmw::barapp::GlassRect part{desk.x * g_scale / canvas.width(), desk.y * g_scale / canvas.height(),
                                      (desk.x + width) * g_scale / canvas.width(),
                                      (desk.y + height) * g_scale / canvas.height()};
    set(card, "kind", text(desk.kind));
    set(card, "size", Value(double(desk.size)));
    set(card, "clear", Value(clear));
    set(card, "tint", brush(look.tint));
    std::uint32_t inkIs = look.ink;
    if (!clear)
    {
        const std::map<std::string, rmw::barapp::Material> made = {
            {"glass", rmw::barapp::Material::Glass}, {"crystal", rmw::barapp::Material::Crystal},
            {"smoke", rmw::barapp::Material::Smoke}, {"metal", rmw::barapp::Material::Metal},
            {"pearl", rmw::barapp::Material::Pearl}, {"aero", rmw::barapp::Material::Aero},
            {"solid", rmw::barapp::Material::Solid}};
        const auto finish = rmw::barapp::readable({made.at(desk.style), plainColor(look.tint),
                                                   desk.style == "crystal" ? rmw::barapp::kCrystalShare : 0.5,
                                                   26.0 * drawn, drawn},
                                                  glass.mean(part), plainColor(look.ink));
        const int w = static_cast<int>(width * drawn);
        const int h = static_cast<int>(height * drawn);
        auto rgb = glass.through(part, w, h);
        const auto behind = glass.mean(part);
        rmw::barapp::lay(rgb, w, h, finish, behind);
        set(card, "ground", Value(rmw::barapp::smoothPicture(rgb, w, h)));
        const auto ground = rmw::barapp::groundOf(finish, behind);
        if (rmw::barapp::contrastOf(plainColor(look.ink), ground) < 3.0)
        {
            const auto ink = rmw::barapp::inkOver(ground);
            inkIs = (std::uint32_t{ink.r} << 16U) | (std::uint32_t{ink.g} << 8U) | ink.b;
        }
    }
    set(card, "ink", brush(inkIs));
    set(card, "accent", brush(look.accent));
    set(card, "on", brush(look.on));
    const std::string kind = desk.kind;
    const auto drawnPx = [&](double length) { return static_cast<int>(std::lround(length * drawn)); };
    if (kind == "clock")
    {
        set(card, "clock",
            Value(Struct{{"hours", text("23")},
                         {"minutes", text("47")},
                         {"day", text("quinta-feira")},
                         {"date", text("31 de dezembro")},
                         {"face", text(desk.face)},
                         {"hour-turn", Value((11 + (47 / 60.0)) / 12)},
                         {"minute-turn", Value(47 / 60.0)}}));
        set(card, "digits", modelOf({text("2"), text("3"), text("4"), text("7")}));
    }
    if (kind == "calendar")
    {
        std::vector<Value> days;
        for (int i = 0; i < 42; ++i)
        {
            const int day = i - 1;
            days.emplace_back(Struct{{"text", text(std::to_string(day < 1    ? 30 + day
                                                                  : day > 31 ? day - 31
                                                                             : day))},
                                     {"today", Value(day == 31)},
                                     {"faint", Value(day < 1 || day > 31)}});
        }
        std::vector<Value> names;
        for (const char* name : {"D", "S", "T", "Q", "Q", "S", "S"})
        {
            names.push_back(text(name));
        }
        set(card, "calendar",
            Value(Struct{{"month", text("dezembro")},
                         {"year", text("2026")},
                         {"weekday", text("quinta")},
                         {"day", text("31")},
                         {"names", modelOf(std::move(names))},
                         {"days", modelOf(std::move(days))}}));
    }
    if (kind == "music")
    {
        const bool sung = desk.face == "letra";
        const double side = sung             ? (desk.size == 2 ? 74 : 46)
                            : desk.size == 0 ? 70
                            : desk.size == 1 ? 124
                                             : 178;
        set(card, "music",
            Value(Struct{{"title", text("Chuva em Shibuya")},
                         {"artist", text("Noites de Neon")},
                         {"has-cover", Value(true)},
                         {"cover", Value(roundPicture(drawnPx(side), drawnPx(side),
                                                      (sung ? (desk.size == 2 ? 16 : 12) : 18) * drawn,
                                                      0xFF7AB8, 0x5B3FD6))},
                         {"playing", Value(true)},
                         {"progress", Value(0.42)},
                         {"empty", text("")},
                         {"lyrics", text(sung ? "on" : "")},
                         {"line", text(g_line)},
                         {"next", text("e a que vem depois dela")},
                         {"turn", Value(2.0)}}));
    }
    if (kind == "photos")
    {
        if (clear)
        {
            const auto size = static_cast<rmw::domain::DeskSize>(desk.size);
            std::vector<rmw::providers::IconPixels> photos;
            for (const auto& place : rmw::barapp::printPlaces(size))
            {
                photos.push_back(landscape(drawnPx(place.photoSide()), photos.size() % 2 == 1));
            }
            const auto sheet =
                rmw::barapp::layPrints(drawnPx(width), drawnPx(height), drawn, rmw::barapp::printPlaces(size),
                                       photos, {200, 190, 210, 255});
            slint::SharedPixelBuffer<slint::Rgba8Pixel> out(static_cast<std::uint32_t>(sheet.width),
                                                            static_cast<std::uint32_t>(sheet.height));
            std::memcpy(out.begin(), sheet.rgba.data(), sheet.rgba.size());
            set(card, "photo", Value(slint::Image(out)));
        }
        else
        {
            set(card, "photo", Value(roundPicture(drawnPx(width), drawnPx(height), 0, 0x3FA7D6, 0xF6C177)));
            set(card, "caption", text("Praia do Rosa, julho"));
        }
    }
    if (kind == "weather")
    {
        std::vector<Value> hours;
        const char* times[] = {"0h", "3h", "6h", "9h", "12h", "15h"};
        const char* icons[] = {"moon", "cloud", "partly", "sun", "sun", "rain"};
        const char* degrees[] = {"19°", "18°", "18°", "23°", "27°", "25°"};
        for (int i = 0; i < 6; ++i)
        {
            hours.emplace_back(
                Struct{{"time", text(times[i])}, {"icon", text(icons[i])}, {"degrees", text(degrees[i])}});
        }
        set(card, "weather",
            Value(Struct{{"city", text("Florianópolis")},
                         {"degrees", text("21°")},
                         {"words", text("Parcialmente nublado")},
                         {"icon", text("partly")},
                         {"range", text("27° / 18°")},
                         {"hours", modelOf(std::move(hours))},
                         {"empty", text("")}}));
    }
    if (kind == "countdown")
    {
        set(card, "count",
            Value(Struct{{"title", text("Viagem")},
                         {"days", text("42")},
                         {"unit", text("dias")},
                         {"date", text("11 de fevereiro")},
                         {"part", Value(0.62)},
                         {"face", text(desk.face == "ring" ? "ring" : "dots")}}));
        set(card, "digits", modelOf({text("4"), text("2")}));
    }
    if (kind == "habits")
    {
        std::vector<Value> habits;
        const char* names[] = {"Ler 10 páginas", "Alongar", "Dormir cedo", "Caminhar", "Estudar", "Violão"};
        for (int i = 0; i < 6; ++i)
        {
            std::vector<Value> week;
            for (int d = 0; d < 7; ++d)
            {
                week.push_back(Value(d < 5 && (d + i) % 4 != 2));
            }
            habits.emplace_back(Struct{{"name", text(names[i])},
                                       {"done", Value((4 + i) % 4 != 2)},
                                       {"week", modelOf(std::move(week))}});
        }
        set(card, "habits", modelOf(std::move(habits)));
        set(card, "heading", text("Hábitos"));
        set(card, "names",
            modelOf({text("S"), text("T"), text("Q"), text("Q"), text("S"), text("S"), text("D")}));
        set(card, "now", Value(4.0));
    }
    if (kind == "tasks")
    {
        std::vector<Value> tasks;
        const char* names[] = {"Mandar o relatório", "Comprar café",         "Ligar para a Ana",
                               "Fechar a mala",      "Pagar a conta de luz", "Regar as plantas"};
        for (int i = 0; i < 6; ++i)
        {
            tasks.emplace_back(Struct{{"text", text(names[i])}, {"done", Value(i == 1)}});
        }
        set(card, "tasks", modelOf(std::move(tasks)));
        set(card, "heading", text("Tarefas"));
        set(card, "left", text("5"));
    }
    if (kind == "water")
    {
        const double whole = desk.size == 0 ? 130 : desk.size == 1 ? 156 : 296;
        const rmw::barapp::WaterVessel vessel(desk.face == "drop" ? rmw::barapp::WaterVessel::Kind::Drop
                                                                  : rmw::barapp::WaterVessel::Kind::Heart,
                                              drawnPx(whole));
        const auto plain = [](std::uint32_t c) {
            return rmw::domain::Color{static_cast<std::uint8_t>(c >> 16U), static_cast<std::uint8_t>(c >> 8U),
                                      static_cast<std::uint8_t>(c), 255};
        };
        const auto water = vessel.with(5.0 / 8.0, 0.6, 1.0, plain(look.accent), plain(look.ink));
        slint::SharedPixelBuffer<slint::Rgba8Pixel> out(static_cast<std::uint32_t>(water.width),
                                                        static_cast<std::uint32_t>(water.height));
        std::memcpy(out.begin(), water.rgba.data(), water.rgba.size());
        set(card, "water", Value(slint::Image(out)));
        set(card, "words", text("5 de 8"));
        set(card, "heading", text("copos"));
    }
    if (kind == "moon")
    {
        const double side = desk.size == 0 ? 84 : desk.size == 1 ? 112 : 220;
        const auto moon = rmw::barapp::moonPicture(drawnPx(side), 0.40);
        slint::SharedPixelBuffer<slint::Rgba8Pixel> out(static_cast<std::uint32_t>(moon.width),
                                                        static_cast<std::uint32_t>(moon.height));
        std::memcpy(out.begin(), moon.rgba.data(), moon.rgba.size());
        set(card, "moon", Value(slint::Image(out)));
        set(card, "heading", text("Quase cheia"));
        set(card, "words", text("90% iluminada"));
    }
    if (kind == "system")
    {
        set(card, "meters",
            modelOf({Value(Struct{{"icon", text("cpu")},
                                  {"name", text("CPU")},
                                  {"value", text("18%")},
                                  {"part", Value(0.18)}}),
                     Value(Struct{{"icon", text("memory")},
                                  {"name", text("Memória")},
                                  {"value", text("61%")},
                                  {"part", Value(0.61)}}),
                     Value(Struct{{"icon", text("shelf")},
                                  {"name", text("Disco")},
                                  {"value", text("74%")},
                                  {"part", Value(0.74)}}),
                     Value(Struct{{"icon", text("battery")},
                                  {"name", text("Bateria")},
                                  {"value", text("82%")},
                                  {"part", Value(0.82)}})}));
    }
    if (kind == "note")
    {
        set(card, "text", text("Um passo de cada vez. O resto é música de fundo."));
    }
    if (kind == "eyes")
    {
        set(card, "look-x", Value(0.7));
        set(card, "look-y", Value(-0.5));
    }
    card->show();
    adapter.resize(static_cast<float>(width), static_cast<float>(height), drawn);
    pass(16); // what is set before it shows is there at once
    if (!clear)
    {
        putPanel(canvas, adapter, desk.x, desk.y, width, height, 26, 0.34, 18);
        return;
    }
    rmw::barapp::Surface surface;
    surface.resize(static_cast<std::uint32_t>(px(width)), static_cast<std::uint32_t>(px(height)), factor());
    surface.paint(
        [&](std::span<slint::Rgb8Pixel> buffer, std::size_t stride) { adapter.draw(buffer, stride); }, true,
        [&](bool white) { set(card, "matte", brush(white ? 0xFFFFFF : 0)); });
    canvas.put(surface.pixels(), static_cast<int>(surface.width()), static_cast<int>(surface.height()),
               px(desk.x), px(desk.y));
}

} // namespace

// ---- the island -----------------------------------------------------------------------------------

struct IslandState
{
    double open = 0.0;
    std::string rest;
    std::string tab = "music";
    bool empty = false;
    bool over = false;
    bool notch = false;
    bool face = true;
    std::string lyrics = "off";
    double bar = 0.0; // how thick the bar is whose middle it takes; 0: none
};

slint::Image coverOf(double side, double radius)
{
    // A cover: a sunset in two colors.
    const int pixels = static_cast<int>(std::lround(side * g_scale * factor()));
    slint::SharedPixelBuffer<slint::Rgba8Pixel> out(static_cast<std::uint32_t>(pixels),
                                                    static_cast<std::uint32_t>(pixels));
    for (int y = 0; y < pixels; ++y)
    {
        for (int x = 0; x < pixels; ++x)
        {
            const double v = static_cast<double>(y) / pixels;
            const double sun =
                std::hypot((static_cast<double>(x) / pixels) - 0.5, v - 0.55) < 0.24 ? 1.0 : 0.0;
            const auto channel = [&](double a, double b, double s) {
                return static_cast<std::uint8_t>(
                    std::clamp((a + ((b - a) * v)) * (1 - sun) + (s * sun), 0.0, 255.0));
            };
            out.begin()[(y * pixels) + x] = {
                channel(255, 90, 255), channel(120, 40, 222), channel(110, 140, 150),
                static_cast<std::uint8_t>(std::lround(
                    rmw::barapp::roundedCover(x, y, pixels, pixels, radius * g_scale * factor()) * 255))};
        }
    }
    return slint::Image(out);
}

void drawIsland(Canvas& canvas, const Look& look, double middle, double top, const IslandState& state)
{
    auto island = make(std::string(rmw::barapp::uiSource("island")));
    Adapter& adapter = *Platform::last;
    set(island, "tint", brush(look.tint));
    set(island, "foreground", brush(look.ink));
    set(island, "accent", brush(look.accent));
    set(island, "on", brush(look.on));
    set(island, "open", Value(state.open));
    set(island, "rest", text(state.rest));
    set(island, "rest-text", text("Sunset Lover"));
    set(island, "levels", modelOf({Value(0.5), Value(1.0), Value(0.35), Value(0.75), Value(0.45)}));
    const bool cut = state.notch || state.bar > 0.0;
    const double snug = state.bar <= 0.0 ? 0.0
                        : state.notch    ? std::clamp(state.bar, 26.0, 40.0)
                                         : std::clamp(state.bar - 8.0, 22.0, 34.0);
    set(island, "notch", Value(cut));
    set(island, "snug", Value(snug));
    set(island, "face", Value(state.face));
    if (cut)
    {
        // As Island::dress() has it: the edge's black, and the light of the cover below.
        const bool plays = state.tab == "music" && !state.empty;
        set(island, "tint", brush(0x07060A));
        set(island, "foreground", brush(0xF6F5FA));
        set(island, "glow", brush(plays ? 0x5A2434 : 0x1A1F38));
        if (!state.empty)
        {
            set(island, "tone", brush(0xFF7E8A));
            set(island, "tone-on", brush(0x2A0A10));
        }
    }
    set(island, "look-x", Value(1.6));
    set(island, "look-y", Value(1.2));
    set(island, "tab", text(state.tab));
    set(island, "now", text("21:48"));
    const auto tab = [](const char* id, const char* icon, const char* name) {
        return Value(Struct{{"id", text(id)}, {"icon", text(icon)}, {"name", text(name)}});
    };
    set(island, "tabs",
        modelOf({tab("music", "music", "Música"), tab("volume", "volume", "Volume"),
                 tab("timer", "timer", "Timer"), tab("tasks", "tasks", "Tarefas"),
                 tab("files", "shelf", "Arquivos")}));
    set(island, "words",
        Value(Struct{
            {"tasks-empty", text("Nada por fazer. Toque em + para anotar algo.")},
            {"files-empty", text("Arraste arquivos para cá e pegue de volta quando precisar")},
            {"files-drop", text("Solte aqui")},
            {"start", text("Começar")},
            {"pause", text("Pausar")},
            {"again", text("De novo")},
            {"over", text("Acabou o tempo!")},
            {"all", text("Tudo")},
            {"lyrics", text("Letra")},
            {"lyrics-why", text("A letra vem de um site aberto, o lrclib.net. Só o nome da música e o do "
                                "artista saem do seu PC.")},
            {"lyrics-on", text("Mostrar a letra")}}));
    set(island, "music",
        Value(Struct{{"title", text(state.empty ? "" : "Sunset Lover")},
                     {"artist", text(state.empty ? "Toque algo e ele aparece aqui" : "Petit Biscuit")},
                     {"has-cover", Value(!state.empty)},
                     {"cover", Value(state.empty ? slint::Image() : coverOf(124, 18))},
                     {"small", Value(state.empty ? slint::Image() : coverOf(22, 6))},
                     {"playing", Value(true)},
                     {"progress", Value(0.42)},
                     {"past", text(state.empty ? "" : "1:39")},
                     {"whole", text(state.empty ? "" : "3:57")},
                     {"empty", text("Nada tocando")},
                     {"lyrics", text(state.lyrics)},
                     {"line", text(g_line)},
                     {"next", text("e a que vem depois dela")},
                     {"turn", Value(3.0)}}));
    set(island, "level", Value(0.62));
    std::vector<Value> apps;
    for (const auto& [index, level, muted] :
         {std::tuple{std::size_t{1}, 0.8, false}, std::tuple{std::size_t{4}, 0.45, false},
          std::tuple{std::size_t{6}, 0.3, true}})
    {
        const App& app = kApps[index];
        apps.emplace_back(Struct{{"name", text(app.name)},
                                 {"picture", Value(appIcon(app.glyph, app.from, app.to, 24))},
                                 {"has-picture", Value(true)},
                                 {"level", Value(level)},
                                 {"muted", Value(muted)}});
    }
    set(island, "apps", modelOf(apps));
    set(island, "remaining", text("17:42"));
    set(island, "part", Value(0.71));
    set(island, "study",
        Value(Struct{{"phase", text("Foco")},
                     {"subject", text("Matemática")},
                     {"has-color", Value(true)},
                     {"color", Value(slint::Brush(slint::Color::from_rgb_uint8(0x7C, 0x6C, 0xF0)))},
                     {"today", text("Hoje 1h20")},
                     {"runs", Value(true)},
                     {"idle", Value(false)},
                     {"rests", Value(false)},
                     {"done", Value(2.0)},
                     {"rounds", Value(4.0)}}));
    set(island, "minutes", Value(25.0));
    const auto task = [](const char* words, bool done) {
        return Value(Struct{{"text", text(words)}, {"done", Value(done)}});
    };
    set(island, "tasks",
        state.empty ? modelOf({})
                    : modelOf({task("Comprar café", true), task("Mandar as fotos da viagem", false),
                               task("Ligar para a oficina", false), task("Regar as plantas", false)}));
    std::vector<Value> files;
    for (const auto& [name, index] :
         {std::pair{"Viagem 2026.zip", std::size_t{2}}, std::pair{"capa-final.png", std::size_t{5}},
          std::pair{"orçamento.xlsx", std::size_t{3}}})
    {
        const App& app = kApps[index];
        files.emplace_back(Struct{{"name", text(name)},
                                  {"picture", Value(appIcon(app.glyph, app.from, app.to, 48))},
                                  {"has-picture", Value(true)}});
    }
    set(island, "files", state.empty ? modelOf({}) : modelOf(files));
    set(island, "files-over", Value(state.over));
    island->show();
    const double wide = number(island, "want-width");
    const double tall = number(island, "want-height");
    const double page = number(island, "page-height");
    adapter.resize(static_cast<float>(wide), static_cast<float>(tall),
                   g_scale * static_cast<float>(factor()));
    pass(700);
    const double restWide = number(island, "rest-width");
    const double restTall = number(island, "rest-height");
    rmw::barapp::CropFrame frame;
    frame.resize(static_cast<std::uint32_t>(px(wide)), static_cast<std::uint32_t>(px(tall)), factor());
    adapter.draw(frame.drawn(), frame.stride());
    frame.painted({0, 0, static_cast<std::uint32_t>(px(wide)) * factor(),
                   static_cast<std::uint32_t>(px(tall)) * factor()});
    const double width = restWide + ((wide - restWide) * state.open);
    const double height = restTall + ((page - restTall) * state.open);
    rmw::barapp::CropFrame::Shape shape;
    shape.left = (wide - width) / 2 * g_scale;
    shape.width = width * g_scale;
    shape.height = height * g_scale;
    const double closed = state.notch ? 13 : restTall / 2;
    shape.radius = (closed + ((26 - closed) * state.open)) * g_scale;
    shape.shadow = state.notch ? 0.42 * state.open : 0.4;
    shape.ears = state.notch ? (9 + (5 * state.open)) * g_scale : 0.0;
    shape.spread = 22 * g_scale;
    const int margin = px(26);
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(px(wide) + (2 * margin)) *
                                      static_cast<std::size_t>(px(tall) + (2 * margin)));
    shape.edge = margin;
    frame.compose(pixels, static_cast<std::uint32_t>(px(wide) + (2 * margin)),
                  static_cast<std::uint32_t>(px(tall) + (2 * margin)), margin, margin, shape);
    canvas.put(pixels, px(wide) + (2 * margin), px(tall) + (2 * margin), px(middle - (wide / 2)) - margin,
               px(top) - margin);
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: barpreview <out-prefix> [scale] [scene...]\n";
        return 2;
    }
    const std::string prefix = argv[1];
    g_scale = argc > 2 ? std::stof(argv[2]) : 1.0F;
    slint::platform::set_platform(std::make_unique<Platform>());

    const auto desktop = [](double width = 1366, double height = 768) {
        return Canvas(px(width), px(height));
    };
    std::vector<std::pair<std::string, std::function<void(const std::string&)>>> scenes;
    for (const auto& c : barCases())
    {
        scenes.emplace_back(c.name, [&](const std::string& file) {
            Canvas canvas = desktop(1366, c.position == Left ? 768 : 240);
            auto bar = makeBar(c, 1);
            putBar(canvas, c, bar);
            canvas.save(file);
        });
    }
    // What the network, the volume, the battery and the clock open.
    scenes.emplace_back("painel-rede", [&](const std::string& file) {
        Canvas canvas = desktop(1560, 760);
        drawControl(canvas, kDiva, 200, 740, {.section = "internet"});
        drawControl(canvas, kSakura, 590, 740,
                    {.section = "internet", .chosen = "Vizinho do 42", .secret = "segredo123", .many = true});
        drawControl(canvas, kTokyo, 980, 740,
                    {.section = "internet",
                     .chosen = "Vizinho do 42",
                     .secret = "segredo123",
                     .trouble = "A senha n\u00E3o est\u00E1 certa. Confira e tente de novo.",
                     .many = true});
        drawControl(canvas, kSnow, 1370, 740,
                    {.section = "internet", .laptop = false, .chosen = "Casa da Ana", .trouble = ""});
        canvas.save(file);
    });
    scenes.emplace_back("painel-sem", [&](const std::string& file) {
        Canvas canvas = desktop(1560, 700);
        drawControl(canvas, kLime, 200, 680, {.section = "internet", .wifi = false, .laptop = false});
        drawControl(
            canvas, kMocha, 590, 680,
            {.section = "internet",
             .words = "O Windows s\u00F3 mostra as redes em volta com a Localiza\u00E7\u00E3o ligada.",
             .button = "Abrir Localiza\u00E7\u00E3o"});
        drawControl(canvas, kSakura, 980, 680,
                    {.section = "internet",
                     .wifiOn = false,
                     .words = "O Wi-Fi est\u00E1 desligado.",
                     .button = "Ligar o Wi-Fi"});
        drawControl(canvas, kTokyo, 1370, 680,
                    {.section = "internet",
                     .chosen = "Escrit\u00F3rio",
                     .trouble = "...",
                     .many = true,
                     .room = 500});
        canvas.save(file);
    });
    scenes.emplace_back("painel-som", [&](const std::string& file) {
        Canvas canvas = desktop(1560, 760);
        drawControl(canvas, kMocha, 200, 740, {.section = "sound"});
        drawControl(canvas, kSnow, 590, 740, {.section = "sound", .wifi = false, .laptop = false});
        drawControl(canvas, kLime, 980, 740, {.section = "battery"});
        drawControl(canvas, kSakura, 1370, 740,
                    {.section = "", .wifi = false, .laptop = false, .sound = false});
        canvas.save(file);
    });
    scenes.emplace_back("painel-dia", [&](const std::string& file) {
        Canvas canvas = desktop(1400, 620);
        drawCalendar(canvas, kDiva, 180, 600, false, true);
        drawCalendar(canvas, kSakura, 525, 600, false, true);
        drawCalendar(canvas, kTokyo, 870, 600, true, false);
        drawCalendar(canvas, kLime, 1215, 600, false, false);
        canvas.save(file);
    });
    // A line of the song that is longer than there is room for on one.
    scenes.emplace_back("comprida", [&](const std::string& file) {
        Canvas canvas = desktop(1366, 640);
        g_line = "uma frase bem mais comprida, que n\u00E3o cabe numa linha s\u00F3";
        IslandState state{1.0, "", "music", false, false};
        state.notch = true;
        state.lyrics = "on";
        drawIsland(canvas, kDiva, 300, 0, state);
        const rmw::barapp::GlassPicture glass(smallOf(canvas), 5.0);
        double x = 60;
        for (const int size : {0, 1, 2})
        {
            drawDesk(canvas, Desk{"music", size, x, 300, "glass", "letra"}, kDiva, glass);
            x += size == 0 ? 180 : 350;
        }
        canvas.save(file);
    });
    scenes.emplace_back("recorte", [&](const std::string& file) {
        Canvas canvas = desktop(1366, 640);
        const auto cut = [](double open, const char* rest, const char* tab, const char* lyrics,
                            bool empty = false, bool face = true) {
            IslandState state{open, rest, tab, empty, false};
            state.notch = true;
            state.lyrics = lyrics;
            state.face = face;
            return state;
        };
        drawIsland(canvas, kDiva, 160, 0, cut(0.0, "music", "music", "off"));
        drawIsland(canvas, kDiva, 420, 0, cut(0.0, "", "music", "off"));
        drawIsland(canvas, kDiva, 640, 0, cut(0.0, "", "music", "off", false, false));
        drawIsland(canvas, kDiva, 860, 0, cut(0.0, "timer", "music", "off"));
        drawIsland(canvas, kDiva, 270, 70, cut(1.0, "", "music", "on"));
        drawIsland(canvas, kDiva, 820, 70, cut(1.0, "", "music", "off"));
        drawIsland(canvas, kDiva, 270, 365, cut(1.0, "", "music", "ask"));
        drawIsland(canvas, kDiva, 820, 300, cut(1.0, "", "volume", "off"));
        canvas.save(file);
    });
    scenes.emplace_back("ilha", [&](const std::string& file) {
        Canvas canvas = desktop(1040, 1000);
        drawIsland(canvas, kDiva, 160, 10, {0.0, "", "music", false, false});
        drawIsland(canvas, kDiva, 400, 10, {0.0, "music", "music", false, false});
        drawIsland(canvas, kDiva, 640, 10, {0.0, "timer", "music", false, false});
        drawIsland(canvas, kDiva, 860, 10, {0.0, "drop", "music", false, false});
        drawIsland(canvas, kDiva, 265, 70, {1.0, "", "music", false, false});
        drawIsland(canvas, kDiva, 775, 70, {1.0, "", "volume", false, false});
        drawIsland(canvas, kMocha, 265, 300, {1.0, "", "timer", false, false});
        drawIsland(canvas, kMocha, 775, 300, {1.0, "", "tasks", false, false});
        drawIsland(canvas, kSakura, 265, 530, {1.0, "", "files", false, false});
        drawIsland(canvas, kSakura, 775, 530, {1.0, "", "files", true, true});
        drawIsland(canvas, kTokyo, 265, 760, {1.0, "", "music", true, false});
        drawIsland(canvas, kTokyo, 775, 760, {0.55, "", "tasks", true, false});
        canvas.save(file);
    });
    // The highlight on its way from one app to the next.
    scenes.emplace_back("slide", [&](const std::string&) {
        const BarCase& c = caseOf("windows");
        auto bar = makeBar(c, 1);
        for (int step = 0; step < 4; ++step)
        {
            Canvas canvas = desktop(1366, 60);
            putBar(canvas, c, bar, [&](DrawnBar& b) {
                if (step == 0)
                {
                    return;
                }
                const std::string& windows = b.prefix["windows"];
                const auto rows = b.instance->get_property(windows + "-windows")->to_array().value();
                std::vector<Value> next;
                for (std::size_t i = 0; i < rows.size(); ++i)
                {
                    Struct item = rows[i].to_struct().value();
                    item.set_field("active", Value(i == (step % 2 == 1 ? 3U : 1U)));
                    next.emplace_back(item);
                }
                auto* model = new Model(next);
                set(b.instance, windows + "-windows", Value(std::shared_ptr<slint::Model<Value>>(model)));
                set(b.instance, windows + "-current", Value(step % 2 == 1 ? 3.0 : 1.0));
                slint::platform::update_timers_and_animations();
                b.adapter->window().request_redraw();
                pass(step * 32);
            });
            canvas.save(prefix + "-slide" + std::to_string(step) + ".ppm");
        }
    });
    scenes.emplace_back("start", [&](const std::string& file) {
        Canvas canvas = desktop(1366, 820);
        auto bar = makeBar(caseOf("dock"), 1);
        const Placed at = putBar(canvas, caseOf("dock"), bar);
        drawStart(canvas, kMocha, at.x + ((at.width - 640) / 2), at.y - 708, true);
        canvas.save(file);
    });
    scenes.emplace_back("menus", [&](const std::string& file) {
        Canvas canvas = desktop(1366, 520);
        auto bar = makeBar(caseOf("windows"), 1);
        const Placed at = putBar(canvas, caseOf("windows"), bar);
        drawTray(canvas, kDiva, at.x + at.width - 220, at.y - 8);
        drawPopup(canvas, kDiva, 520, at.y - 8,
                  {{"", "Navegador", "", true},
                   {"new", "Abrir outra janela", "plus"},
                   {"pin", "Fixar na barra", "pin"},
                   {"", "", ""},
                   {"close", "Fechar janela", "close", false, true}},
                  1);
        drawPopup(canvas, kDiva, 140, at.y - 8,
                  {{"edit", "Editar a barra", "edit"},
                   {"looks", "Trocar o visual", "palette"},
                   {"", "", ""},
                   {"desktop", "Mostrar a área de trabalho", "desktop"},
                   {"tasks", "Gerenciador de Tarefas", "pulse"},
                   {"settings", "Configurações do Ricing Manager", "sliders"}},
                  0);
        drawTip(canvas, kDiva, 830, at.y - 10, "Chuva em Shibuya - YouTube\nMais uma janela");
        canvas.save(file);
    });

    for (int tab = 0; tab < 6; ++tab)
    {
        scenes.emplace_back("editar" + std::to_string(tab), [&, tab](const std::string& file) {
            Canvas canvas = desktop(1000, 440);
            const Look& look = tab % 2 == 0 ? kMocha : kSakura;
            auto bar = makeBar(caseOf("dock"), 1);
            const Placed at = putBar(canvas, caseOf("dock"), bar);
            drawCustomize(canvas, look, 500, at.y - 10, tab);
            canvas.save(file);
        });
    }
    const auto deskScene = [&](const std::string& name, const Look& look, std::vector<Desk> desks) {
        scenes.emplace_back(name, [&, look, desks](const std::string& file) {
            Canvas canvas = desktop(1420, 760);
            const rmw::barapp::GlassPicture glass(smallOf(canvas), 5.0);
            for (const Desk& desk : desks)
            {
                drawDesk(canvas, desk, look, glass);
            }
            canvas.save(file);
        });
    };
    deskScene("desk1", kDiva,
              {{"clock", 1, 30, 30, "glass", "digital"},
               {"clock", 0, 374, 30, "glass", "digital"},
               {"clock", 0, 546, 30, "glass", "dots"},
               {"clock", 1, 718, 30, "glass", "dots"},
               {"clock", 1, 1062, 30, "glass", "analog"},
               {"calendar", 1, 30, 202},
               {"calendar", 0, 374, 202},
               {"music", 0, 546, 202},
               {"music", 1, 718, 202},
               {"weather", 1, 1062, 202},
               {"habits", 1, 30, 374},
               {"tasks", 1, 374, 374},
               {"water", 0, 718, 374},
               {"system", 0, 890, 374},
               {"countdown", 1, 1062, 374},
               {"system", 1, 30, 546},
               {"note", 1, 374, 546},
               {"eyes", 0, 718, 546},
               {"countdown", 0, 890, 546},
               {"photos", 1, 1062, 546}});
    deskScene("perto", kDiva,
              {{"music", 1, 30, 30, "glass", "letra"},
               {"music", 0, 374, 30, "glass", "letra"},
               {"music", 2, 546, 30, "glass", "letra"},
               {"habits", 1, 30, 202},
               {"habits", 0, 374, 202},
               {"photos", 2, 890, 30, "clear"},
               {"countdown", 0, 30, 374},
               {"countdown", 1, 202, 374},
               {"water", 0, 546, 374},
               {"water", 1, 718, 374},
               {"photos", 1, 1062, 374, "clear"},
               {"photos", 0, 30, 546, "clear"},
               {"habits", 2, 202, 546},
               {"countdown", 2, 546, 546},
               {"water", 2, 890, 546}});
    for (const auto& [name, look] : {std::pair{"materiais", kDiva}, std::pair{"materiais2", kSakura}})
    {
        deskScene(name, look,
                  {{"clock", 1, 30, 30, "glass", "dots"},
                   {"clock", 1, 374, 30, "crystal", "dots"},
                   {"clock", 1, 718, 30, "smoke", "dots"},
                   {"clock", 1, 1062, 30, "metal", "dots"},
                   {"habits", 1, 30, 202, "pearl"},
                   {"habits", 1, 374, 202, "crystal"},
                   {"habits", 1, 718, 202, "metal"},
                   {"water", 0, 1062, 202, "pearl"},
                   {"water", 0, 1234, 202, "crystal"},
                   {"weather", 2, 30, 374, "crystal"},
                   {"music", 2, 374, 374, "pearl", "letra"},
                   {"calendar", 2, 718, 374, "smoke"},
                   {"music", 2, 1062, 374, "metal", "letra"}});
    }
    deskScene("desk2", kSakura,
              {{"clock", 2, 30, 30, "glass", "digital"},
               {"calendar", 2, 374, 30},
               {"music", 2, 718, 30},
               {"weather", 2, 1062, 30},
               {"clock", 1, 30, 374, "clear", "digital"},
               {"weather", 0, 374, 374},
               {"clock", 0, 546, 374, "solid", "analog"},
               {"habits", 2, 718, 374},
               {"tasks", 2, 1062, 374},
               {"water", 1, 30, 546},
               {"eyes", 1, 374, 546}});

    // A whole look, out of a list of what is in it (one thing a line), as it is on a screen:
    //   screen <width> <height> <picture.ppm>
    //   bar <position> <thickness> <radius> <margin> <length: 0 fits, -1 whole> <material> <tint> <ink>
    //   <accent> <on> <share> <left> <center> <right> widget <kind> <size> <x> <y> <material> <face> <tint>
    //   <ink> <accent> <on> island <accent> [<top> <thickness of the bar it lies in>] pet <coat> <x>
    scenes.emplace_back("look", [&](const std::string& file) {
        std::ifstream in(argc > 4 ? argv[4] : "look.txt");
        std::unique_ptr<Canvas> canvas;
        std::unique_ptr<rmw::barapp::GlassPicture> glass;
        const std::map<std::string, rmw::barapp::Material> made = {
            {"acrylic", rmw::barapp::Material::Glass},   {"glass", rmw::barapp::Material::Glass},
            {"crystal", rmw::barapp::Material::Crystal}, {"smoke", rmw::barapp::Material::Smoke},
            {"metal", rmw::barapp::Material::Metal},     {"pearl", rmw::barapp::Material::Pearl},
            {"aero", rmw::barapp::Material::Aero}};
        const auto list = [](const std::string& joined) {
            std::vector<std::string> out;
            std::stringstream parts(joined);
            for (std::string one; std::getline(parts, one, ',');)
            {
                if (one != "-")
                {
                    out.push_back(one);
                }
            }
            return out;
        };
        Placed barAt;
        for (std::string line; std::getline(in, line);)
        {
            std::istringstream words(line);
            std::string what;
            words >> what;
            if (what == "screen")
            {
                double width = 0;
                double height = 0;
                std::string picture;
                words >> width >> height >> picture;
                canvas = std::make_unique<Canvas>(px(width), px(height));
                if (!canvas->paper(picture))
                {
                    std::cerr << "no picture: " << picture << "\n";
                }
                glass = std::make_unique<rmw::barapp::GlassPicture>(smallOf(*canvas), 5.0);
            }
            else if (what == "bar")
            {
                BarCase c{"look", Bottom, 0, 60, 20, 10, kDiva, {}, {}, {}, false, std::nullopt};
                std::string position;
                std::string material;
                std::string left;
                std::string center;
                std::string right;
                words >> position >> c.thickness >> c.radius >> c.margin >> c.length >> material >>
                    std::hex >> c.look.tint >> c.look.ink >> c.look.accent >> c.look.on >> std::dec >>
                    c.look.opacity >> left >> center >> right;
                c.position = position == "top" ? Top : position == "left" ? Left : Bottom;
                c.left = list(left);
                c.center = list(center);
                c.right = list(right);
                if (const auto known = made.find(material); known != made.end())
                {
                    c.material = known->second;
                }
                auto bar = makeBar(c, 1);
                barAt = putBar(*canvas, c, bar);
            }
            else if (what == "widget")
            {
                Desk desk{"", 1, 0, 0};
                std::string kind;
                Look look = kDiva;
                words >> kind >> desk.size >> desk.x >> desk.y >> desk.style >> desk.face >> std::hex >>
                    look.tint >> look.ink >> look.accent >> look.on >> std::dec;
                desk.kind = kind.c_str();
                drawDesk(*canvas, desk, look, *glass);
            }
            else if (what == "island")
            {
                IslandState state{0.0, "music", "music", false, false};
                Look look = kDiva;
                double top = 0.0;
                words >> std::hex >> look.accent >> std::dec >> top >> state.bar;
                state.notch = top <= 0.0;
                drawIsland(*canvas, look, canvas->width() / static_cast<double>(g_scale) / 2,
                           state.notch ? 0.0
                                       : top + ((state.bar - std::clamp(state.bar - 8.0, 22.0, 34.0)) / 2.0),
                           state);
            }
            else if (what == "pet")
            {
                std::string coat;
                double x = 0;
                words >> coat >> x;
                const int side = px(38.0 * rmw::barapp::petTimes(rmw::domain::DeskSize::Medium));
                const auto cat = rmw::barapp::petPortrait("cat", coat, side);
                std::vector<std::uint32_t> pixels;
                for (std::size_t i = 0; i + 3 < cat.rgba.size(); i += 4)
                {
                    const std::uint32_t a = cat.rgba[i + 3];
                    pixels.push_back((a << 24U) | ((cat.rgba[i] * a / 255U) << 16U) |
                                     ((cat.rgba[i + 1] * a / 255U) << 8U) | (cat.rgba[i + 2] * a / 255U));
                }
                canvas->put(pixels, cat.width, cat.height, px(barAt.x + barAt.width - x),
                            px(barAt.y) - cat.height + px(1));
            }
        }
        canvas->save(file);
    });

    std::vector<std::string> wanted(argv + std::min(argc, 3), argv + argc);
    for (const auto& [name, draw] : scenes)
    {
        if (wanted.empty() || std::ranges::find(wanted, name) != wanted.end())
        {
            draw(prefix + "-" + name + ".ppm");
        }
    }
    return 0;
}
