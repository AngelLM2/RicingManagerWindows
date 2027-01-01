// Draws the settings window without Windows: the .slint files read as they are, with the renderer the app
// uses (Slint's software one), filled with sample data, into pictures.
//
//   preview <file.slint> <out-prefix> <width> <height> <scale> <data.json|-> <steps>
//
// `data.json` (sample.py): {"Api": {"page": ...}, "window": {...}}. A string "$#RRGGBB" is a color, "img:<path>"
// a picture. `steps`, by commas: 400 (let 400 ms pass and take a picture), c10/20 (click), m10/20 (point at),
// w10/20/-120 (wheel), ktab or kx (a key). Writes <out-prefix>-0.ppm, -1.ppm...
#define SLINT_FEATURE_INTERPRETER
#include <nlohmann/json.hpp>
#include <slint-interpreter.h>
#include <slint-platform.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace
{

using nlohmann::json;
using slint::interpreter::Struct;
using slint::interpreter::Value;

class Adapter : public slint::platform::WindowAdapter
{
public:
    Adapter(std::uint32_t width, std::uint32_t height)
        : m_size({width, height})
    {
    }
    slint::PhysicalSize size() override { return m_size; }
    slint::platform::AbstractRenderer& renderer() override { return m_renderer; }

    void save(const std::string& file)
    {
        std::vector<slint::Rgb8Pixel> pixels(static_cast<std::size_t>(m_size.width) * m_size.height);
        m_renderer.render(pixels, m_size.width);
        std::ofstream out(file, std::ios::binary);
        out << "P6\n" << m_size.width << " " << m_size.height << "\n255\n";
        out.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size() * 3));
    }

private:
    slint::platform::SoftwareRenderer m_renderer{slint::platform::SoftwareRenderer::RepaintBufferType::NewBuffer};
    slint::PhysicalSize m_size;
};

class Platform : public slint::platform::Platform
{
public:
    Platform(std::uint32_t width, std::uint32_t height)
        : m_width(width)
        , m_height(height)
    {
    }
    static inline Adapter* window = nullptr;
    std::unique_ptr<slint::platform::WindowAdapter> create_window_adapter() override
    {
        auto adapter = std::make_unique<Adapter>(m_width, m_height);
        window = adapter.get();
        return adapter;
    }

private:
    std::uint32_t m_width;
    std::uint32_t m_height;
};

Value valueOf(const json& j)
{
    if (j.is_boolean())
    {
        return {j.get<bool>()};
    }
    if (j.is_number())
    {
        return {j.get<double>()};
    }
    if (j.is_string())
    {
        const auto text = j.get<std::string>();
        if (text == "img:")
        {
            return {slint::Image()};
        }
        if (text.starts_with("img:"))
        {
            return {slint::Image::load_from_path(slint::SharedString(text.substr(4)))};
        }
        if (text.size() == 8 && text.starts_with("$#"))
        {
            const auto rgb = static_cast<std::uint32_t>(std::stoul(text.substr(2), nullptr, 16));
            return {slint::Brush(slint::Color::from_rgb_uint8((rgb >> 16U) & 0xFFU, (rgb >> 8U) & 0xFFU, rgb & 0xFFU))};
        }
        return {slint::SharedString(text)};
    }
    if (j.is_array())
    {
        slint::SharedVector<Value> items;
        for (const auto& item : j)
        {
            items.push_back(valueOf(item));
        }
        return {items};
    }
    Struct fields;
    for (const auto& [name, item] : j.items())
    {
        fields.set_field(name, valueOf(item));
    }
    return {fields};
}

void pass(std::chrono::milliseconds time)
{
    for (auto left = time; left.count() > 0; left -= std::chrono::milliseconds(16))
    {
        std::this_thread::sleep_for(std::min(left, std::chrono::milliseconds(16)));
        slint::platform::update_timers_and_animations();
    }
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 8)
    {
        std::cerr << "usage: preview <file.slint> <out-prefix> <width> <height> <scale> <data.json|-> <steps>\n";
        return 2;
    }
    const std::string prefix = argv[2];
    const float width = std::stof(argv[3]);
    const float height = std::stof(argv[4]);
    const float scale = std::stof(argv[5]);
    slint::platform::set_platform(
        std::make_unique<Platform>(static_cast<std::uint32_t>(width * scale), static_cast<std::uint32_t>(height * scale)));

    slint::interpreter::ComponentCompiler compiler;
    compiler.set_style("fluent");
    const auto definition = compiler.build_from_path(argv[1]);
    for (const auto& item : compiler.diagnostics())
    {
        std::cerr << std::string(item.source_file) << ":" << item.line << ":" << item.column << ": " << std::string(item.message) << "\n";
    }
    if (!definition)
    {
        return 1;
    }
    const auto instance = definition->create();
    if (std::string_view(argv[6]) != "-")
    {
        std::ifstream file(argv[6]);
        const json data = json::parse(file);
        for (const auto& [global, values] : data.items())
        {
            for (const auto& [name, item] : values.items())
            {
                if (!(global == "window" ? instance->set_property(name, valueOf(item))
                                         : instance->set_global_property(global, name, valueOf(item))))
                {
                    std::cerr << "no such property: " << global << "." << name << "\n";
                }
            }
        }
    }
    instance->show();
    auto& window = const_cast<slint::Window&>(instance->window());
    window.dispatch_scale_factor_change_event(scale);
    window.dispatch_resize_event(slint::LogicalSize({width, height}));

    int pictures = 0;
    std::stringstream steps(argv[7]);
    for (std::string step; std::getline(steps, step, ',');)
    {
        float x = 0;
        float y = 0;
        float turn = 0;
        std::sscanf(step.c_str() + 1, "%f/%f/%f", &x, &y, &turn);
        const slint::LogicalPosition at({x, y});
        switch (step.empty() ? ' ' : step[0])
        {
        case 'm':
            window.dispatch_pointer_move_event(at);
            break;
        case 'c':
            window.dispatch_pointer_move_event(at);
            window.dispatch_pointer_press_event(at, slint::PointerEventButton::Left);
            pass(std::chrono::milliseconds(20));
            window.dispatch_pointer_release_event(at, slint::PointerEventButton::Left);
            break;
        case 'w':
            window.dispatch_pointer_scroll_event(at, 0, turn);
            break;
        case 'k': {
            const slint::SharedString key(step == "ktab" ? "\t" : step.substr(1));
            window.dispatch_key_press_event(key);
            window.dispatch_key_release_event(key);
            break;
        }
        default:
            pass(std::chrono::milliseconds(std::stoi(step)));
            Platform::window->save(prefix + "-" + std::to_string(pictures++) + ".ppm");
            break;
        }
    }
    return 0;
}
