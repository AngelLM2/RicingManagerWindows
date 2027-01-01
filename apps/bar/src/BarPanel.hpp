#pragma once

#include "PanelLook.hpp"

#include <slint-interpreter.h>

#include <chrono>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace rmw::barapp
{

// A panel one of the bar's widgets opens in place of a flyout of Windows' (the control panel, the calendar).
// It is made the first time it opens, and given back some time after it closed: who never opens one pays
// nothing for it. UI thread.
class BarPanel
{
public:
    BarPanel(const BarPanel&) = delete;
    BarPanel& operator=(const BarPanel&) = delete;
    BarPanel(BarPanel&&) = delete;
    BarPanel& operator=(BarPanel&&) = delete;

    // A click on the widget `page` is of, in `bar` (its window: HWND): opens it there; goes to that page when
    // it is open on another; closes it when it is open on that one. False when it cannot be made (the reason
    // is in the log): Windows' own opens then.
    [[nodiscard]] bool toggle(const BuiltUi& bar, void* barWindow, std::string_view page);
    void hide();
    [[nodiscard]] bool shown() const noexcept { return m_window != nullptr && m_window->shown(); }
    // Before the platform goes.
    void shutdown();

protected:
    using Value = slint::interpreter::Value;

    explicit BarPanel(std::string_view screen) noexcept // a literal: makeUi()'s name
        : m_screen(screen)
    {
    }
    ~BarPanel() = default; // (never deleted through this: each is a static of its own)

    // Its screen, not shown: the one of its name that was built with rmw-bar, unless it has one of its own.
    [[nodiscard]] virtual Menu make() { return makeMenu(m_screen); }
    virtual void made() = 0; // just made: its words, its callbacks
    // It is about to open: whoever it asks starts now. It waits for ready(), a moment at most.
    virtual void opening() = 0;
    [[nodiscard]] virtual bool ready() const = 0;
    virtual void turned(std::string_view page) = 0; // another page
    virtual void closed() = 0;                      // nothing is held of Windows' from here on
    virtual void forgotten() {}                     // given back

    [[nodiscard]] const BuiltUi& ui() const { return *m_instance; }
    [[nodiscard]] bool there() const noexcept { return m_instance != nullptr; }
    void set(const char* property, const Value& value) const;
    void say(const char* property, std::string_view words) const;
    void setRows(const char* property, const BuiltUi::Rows& rows) const; // followed: a row that changes shows
    void answers(const char* callback, std::function<void(std::span<const Value>)> how) const;
    // Rows came or went.
    void rowsChanged();
    [[nodiscard]] double scale() const noexcept { return m_anchor.scale; }

private:
    bool ensure();
    void show();
    void refit();
    [[nodiscard]] bar::Rect wanted() const;
    void rest();

    std::string_view m_screen;
    Ui m_instance;
    MenuWindow* m_window = nullptr; // Slint owns it
    PanelLook m_look;
    PanelAnchor m_anchor;
    void* m_bar = nullptr; // HWND
    std::string m_page;
    bool m_waiting = false; // asked for, and not on the screen yet
    std::chrono::steady_clock::time_point m_asked;
    slint::Timer m_wait;
    slint::Timer m_rest;
};

} // namespace rmw::barapp
