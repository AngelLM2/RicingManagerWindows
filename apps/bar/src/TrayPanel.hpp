#pragma once

#include "PanelLook.hpp"

#include "rmw/bar/Geometry.hpp"
#include "rmw/domain/Rice.hpp"

#include <slint-interpreter.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

namespace rmw::barapp
{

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
    // In the colors of `bar`, over the bar's window; closes it when open (or when this very click just did).
    void toggle(const slint::interpreter::ComponentInstance& bar, void* barWindow);
    void hide();
    [[nodiscard]] bool shown() const noexcept;
    [[nodiscard]] bar::Rect rect() const noexcept { return m_rect; }

private:
    TrayPanel() = default;
    [[nodiscard]] bar::Rect wanted() const;

    std::optional<slint::ComponentHandle<slint::interpreter::ComponentInstance>> m_instance;
    MenuWindow* m_window = nullptr; // Slint owns it
    Events m_events;
    PanelLook m_look;
    PanelAnchor m_anchor; // where the bar and the mouse were when it opened: it does not follow them
    bar::Rect m_rect;
};

} // namespace rmw::barapp
