#pragma once

#include <slint-platform.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <vector>

// A platform whose windows are only a renderer and a size, for the tests that look at pixels and press on
// things.
namespace rmw::test
{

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
    [[nodiscard]] std::vector<slint::Rgb8Pixel> picture()
    {
        std::vector<slint::Rgb8Pixel> pixels(std::size_t{m_size.width} * m_size.height);
        [[maybe_unused]] const auto region = m_renderer.render(pixels, m_size.width);
        return pixels;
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

// Once a process: an executable of its own for the tests that use it.
inline void ensureHeadless()
{
    static const bool once = [] {
        slint::platform::set_platform(std::make_unique<HeadlessPlatform>());
        return true;
    }();
    static_cast<void>(once);
}

} // namespace rmw::test
