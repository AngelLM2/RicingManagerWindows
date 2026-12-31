#pragma once

#include "PanelLook.hpp"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::barapp
{

// A row of a right click's menu. No id and no label: a line between two groups.
struct PopupRow
{
    std::string id;
    std::string label;
    std::string_view icon; // a line icon's name (apps/bar/ui/icons); a literal
    bool checked = false;
    bool danger = false;
    bool heading = false; // the name of what the menu is of; not to be chosen
};

// The menu a right click opens, over the bar, in its colors (apps/bar/ui/popup.slint). One at a time; made at
// the first click (or before, warmUp()).
class PopupMenu
{
public:
    static PopupMenu& instance();
    PopupMenu(const PopupMenu&) = delete;
    PopupMenu& operator=(const PopupMenu&) = delete;
    PopupMenu(PopupMenu&&) = delete;
    PopupMenu& operator=(PopupMenu&&) = delete;

    // Opens it from `barWindow` (HWND) at the mouse. `chosen` is called with the id of the row, once the menu
    // is closing. `owner`: whose menu it is, for forget().
    void show(const slint::interpreter::ComponentInstance& bar, void* barWindow, std::vector<PopupRow> rows,
              std::function<void(std::string_view id)> chosen, const void* owner = nullptr);
    // From anything else, in these colors.
    void show(const PanelLook& look, const PanelAnchor& anchor, void* barWindow, std::vector<PopupRow> rows,
              std::function<void(std::string_view id)> chosen, const void* owner);
    // `owner` goes: nothing of its menu is called anymore.
    void forget(const void* owner);
    [[nodiscard]] bool openFor(const void* owner) const noexcept
    {
        return m_window != nullptr && m_window->shown() && m_owner == owner;
    }
    void warmUp();
    void hide();
    // Before the platform goes.
    void shutdown();

private:
    PopupMenu() = default;
    ~PopupMenu() = default;
    bool ensure();

    std::optional<slint::ComponentHandle<slint::interpreter::ComponentInstance>> m_instance;
    MenuWindow* m_window = nullptr; // Slint owns it
    std::function<void(std::string_view)> m_chosen;
    const void* m_owner = nullptr;
};

} // namespace rmw::barapp
