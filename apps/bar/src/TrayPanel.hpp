#pragma once

#include "MenuWindow.hpp"

#include "rmw/bar/Geometry.hpp"
#include "rmw/domain/Rice.hpp"

#include <slint-interpreter.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace rmw::barapp
{

// Where the panel goes: on the bar's inner side, centered on `at` (the click) along the bar, inside the
// monitor's work area. Physical pixels.
[[nodiscard]] bar::Rect trayPanelRect(domain::BarPosition edge, const bar::Rect& barRect,
                                      const bar::Rect& work, std::int32_t atX, std::int32_t atY,
                                      std::int32_t width, std::int32_t height, std::int32_t gap) noexcept;

// The apps in the background, in a panel the tray's chevron opens over the bar
// (apps/bar/ui/tray-panel.slint).
class TrayPanel
{
public:
    struct Events
    {
        std::function<void(int index, int kind)> act; // as RmwTray's
        std::function<void(bool open)> opened;
    };

    // nullptr when it cannot be made (the reason is in the log).
    static std::unique_ptr<TrayPanel> create(Events events);
    ~TrayPanel();
    TrayPanel(const TrayPanel&) = delete;
    TrayPanel& operator=(const TrayPanel&) = delete;
    TrayPanel(TrayPanel&&) = delete;
    TrayPanel& operator=(TrayPanel&&) = delete;

    // What it shows: a model of RmwTrayItem, for good (its rows change in place)...
    void setIcons(const slint::interpreter::Value& icons);
    // ... and, once they changed, the size it needs.
    void refit();
    // In the colors of `bar`, over the bar's window; closes it when open.
    void toggle(const slint::interpreter::ComponentInstance& bar, void* barWindow);
    void hide();
    [[nodiscard]] bool shown() const noexcept;
    [[nodiscard]] bar::Rect rect() const noexcept { return m_rect; }

private:
    TrayPanel() = default;
    void place();

    std::optional<slint::ComponentHandle<slint::interpreter::ComponentInstance>> m_instance;
    MenuWindow* m_window = nullptr; // Slint owns it
    Events m_events;
    void* m_bar = nullptr; // HWND
    domain::BarPosition m_edge = domain::BarPosition::Bottom;
    std::int32_t m_atX = 0;
    std::int32_t m_atY = 0;
    bar::Rect m_rect;
};

} // namespace rmw::barapp
