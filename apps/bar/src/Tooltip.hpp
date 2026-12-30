#pragma once

#include <slint.h>

#include <windows.h>

#include <commctrl.h>

#include <functional>
#include <memory>
#include <string>

namespace rmw::barapp
{

// The bar's tips: one standard tooltip for the whole process, placed by hand (above the cursor on a bar at
// the bottom of the screen, below it otherwise), shown after the mouse rests on something for a moment.
class Tooltip
{
public:
    static Tooltip& instance();
    Tooltip(const Tooltip&) = delete;
    Tooltip& operator=(const Tooltip&) = delete;
    Tooltip(Tooltip&&) = delete;
    Tooltip& operator=(Tooltip&&) = delete;

    // The mouse came to something: its tip, asked for when it is time (empty: none), `shown` once it is up.
    void rest(std::function<std::string()> text, std::function<void()> shown = {});
    // The mouse left, or something was clicked.
    void hide();
    // Before the platform goes: no timer of ours outlives it.
    void shutdown();

private:
    Tooltip() = default;
    ~Tooltip() = default;
    bool ensure();
    bool show(const std::string& text, POINT at);

    HWND m_window = nullptr;
    TTTOOLINFOW m_tool{};
    std::wstring m_text = L" ";
    std::unique_ptr<slint::Timer> m_timer;
};

} // namespace rmw::barapp
