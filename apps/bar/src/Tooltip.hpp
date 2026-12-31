#pragma once

#include "PanelLook.hpp"

#include <slint.h>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace rmw::barapp
{

// The bar's tips, in its colors (apps/bar/ui/tip.slint): one for the whole process, over the bar's inner
// side, shown after the mouse rests on something for a moment; from one thing to the next, at once.
class Tooltip
{
public:
    static Tooltip& instance();
    Tooltip(const Tooltip&) = delete;
    Tooltip& operator=(const Tooltip&) = delete;
    Tooltip(Tooltip&&) = delete;
    Tooltip& operator=(Tooltip&&) = delete;

    // How the bars look (their edge is found under the mouse).
    void setLook(const PanelLook& look);
    // The mouse came to something: its tip, asked for when it is time (empty: none), `shown` once it is up.
    void rest(std::function<std::string()> text, std::function<void()> shown = {});
    // At once: what it says has just changed under the mouse (the wheel turned).
    void tell(std::string text);
    // The mouse left, or something was clicked.
    void hide();
    // Before the platform goes: no timer of ours outlives it.
    void shutdown();

private:
    Tooltip() = default;
    ~Tooltip() = default;
    bool ensure();
    bool show(std::string text);

    std::optional<slint::ComponentHandle<slint::interpreter::ComponentInstance>> m_instance;
    MenuWindow* m_window = nullptr; // Slint owns it
    PanelLook m_look;
    std::chrono::steady_clock::time_point m_hiddenAt;
    std::unique_ptr<slint::Timer> m_timer;
};

} // namespace rmw::barapp
