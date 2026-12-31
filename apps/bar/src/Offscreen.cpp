#include "Offscreen.hpp"

#include "EmbeddedUi.hpp"
#include "Surface.hpp"

#include <slint-interpreter.h>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

class OffscreenWindow final : public slint::platform::WindowAdapter
{
public:
    slint::platform::AbstractRenderer& renderer() override { return m_renderer; }
    slint::PhysicalSize size() override { return m_size; }
    void resize(int width, int height, double scale)
    {
        m_size = slint::PhysicalSize({static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)});
        window().dispatch_scale_factor_change_event(static_cast<float>(scale));
        window().dispatch_resize_event(
            slint::LogicalSize({static_cast<float>(width / scale), static_cast<float>(height / scale)}));
    }
    void draw(std::span<slint::Rgb8Pixel> buffer, std::size_t stride)
    {
        [[maybe_unused]] const auto region = m_renderer.render(buffer, stride);
    }

private:
    slint::platform::SoftwareRenderer m_renderer{
        slint::platform::SoftwareRenderer::RepaintBufferType::NewBuffer};
    slint::PhysicalSize m_size{slint::Size<std::uint32_t>{1, 1}};
};

// UI thread only.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
bool g_wantsWindow = false;
OffscreenWindow* g_created = nullptr;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

} // namespace

bool offscreenWantsWindow() noexcept
{
    return g_wantsWindow;
}

std::unique_ptr<slint::platform::WindowAdapter> makeOffscreenWindow()
{
    auto window = std::make_unique<OffscreenWindow>();
    g_created = window.get();
    return window;
}

std::unique_ptr<OffscreenView> OffscreenView::make(const slint::interpreter::ComponentDefinition& definition)
{
    g_wantsWindow = true;
    g_created = nullptr;
    auto instance = definition.create();
    g_wantsWindow = false;
    OffscreenWindow* const window = std::exchange(g_created, nullptr);
    if (window == nullptr)
    {
        return nullptr;
    }
    instance->show();
    return std::unique_ptr<OffscreenView>(new OffscreenView(std::move(instance), window));
}

OffscreenView::~OffscreenView()
{
    m_instance->hide();
}

void OffscreenView::resize(int width, int height, double scale)
{
    static_cast<OffscreenWindow*>(m_window)->resize(width, height, scale);
}

void OffscreenView::draw(std::span<slint::Rgb8Pixel> buffer, std::size_t stride)
{
    static_cast<OffscreenWindow*>(m_window)->draw(buffer, stride);
}

providers::IconPixels lineIconPixels(std::string_view icon, int side, const domain::Color& color)
{
    side = std::clamp(side, 8, 512);
    slint::interpreter::ComponentCompiler compiler;
    // After base.slint, whose icon it draws.
    const auto definition = compiler.build_from_source(std::string(uiSource("base")) + R"(
export component Shot inherits Window {
    in property <color> matte;
    in property <color> ink;
    in property <string> name;
    background: root.matte;
    RmwIcon { name: root.name; size: root.width; colorize: root.ink; }
})",
                                                       "icon.slint");
    if (!definition)
    {
        return {};
    }
    const auto view = OffscreenView::make(*definition);
    if (!view)
    {
        return {};
    }
    const auto& instance = view->instance();
    instance->set_property("name", Value(slint::SharedString(icon)));
    instance->set_property("ink",
                           Value(slint::Brush(slint::Color::from_rgb_uint8(color.r, color.g, color.b))));
    constexpr int kFactor = 2;
    view->resize(side * kFactor, side * kFactor, 1.0);
    Surface surface;
    surface.resize(static_cast<std::uint32_t>(side), static_cast<std::uint32_t>(side), kFactor);
    surface.paint([&](std::span<slint::Rgb8Pixel> buffer, std::size_t stride) { view->draw(buffer, stride); },
                  true,
                  [&](bool white) {
                      instance->set_property(
                          "matte", Value(slint::Brush(white ? slint::Color::from_rgb_uint8(255, 255, 255)
                                                            : slint::Color::from_rgb_uint8(0, 0, 0))));
                  });
    providers::IconPixels out;
    out.width = side;
    out.height = side;
    out.rgba.reserve(surface.pixels().size() * 4);
    for (const std::uint32_t p : surface.pixels())
    {
        const std::uint32_t a = p >> 24U;
        const auto straight = [a](std::uint32_t c) {
            return static_cast<std::uint8_t>(a == 0 ? 0 : std::min(255U, c * 255U / a));
        };
        out.rgba.insert(out.rgba.end(), {straight((p >> 16U) & 0xFFU), straight((p >> 8U) & 0xFFU),
                                         straight(p & 0xFFU), static_cast<std::uint8_t>(a)});
    }
    return out;
}

} // namespace rmw::barapp
