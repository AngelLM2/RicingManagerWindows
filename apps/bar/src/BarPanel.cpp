#include "BarPanel.hpp"

#include "EmbeddedUi.hpp"
#include "Glass.hpp"
#include "Trim.hpp"
#include "Widgets.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace rmw::barapp
{
namespace
{

using namespace std::chrono_literals;

constexpr double kGap = 8.0; // from the bar and the edges, logical px
constexpr double kRadius = 16.0;
// What Windows is asked for is there in a few milliseconds. Shown before it, the panel would jump at each
// answer; waited for longer, the click would seem lost.
constexpr auto kPatience = 220ms;
constexpr auto kRestsAfter = 40s;

} // namespace

void BarPanel::set(const char* property, const Value& value) const
{
    if (!(*m_instance)->set_property(property, value))
    {
        log::warn("{} panel: no {}", m_source, property);
    }
}

void BarPanel::say(const char* property, std::string_view words) const
{
    set(property, Value(slint::SharedString(words)));
}

void BarPanel::answers(const char* callback, std::function<void(std::span<const Value>)> how)
{
    if (!(*m_instance)->set_callback(callback, [how = std::move(how)](std::span<const Value> arguments) {
            how(arguments);
            return Value();
        }))
    {
        log::warn("{} panel: no {}", m_source, callback);
    }
}

bool BarPanel::ensure()
{
    m_rest.stop();
    if (m_instance)
    {
        return true;
    }
    const auto from = std::chrono::steady_clock::now();
    Menu menu = makeMenu(std::string(uiSource(m_source)), m_source);
    if (menu.window == nullptr)
    {
        return false;
    }
    m_instance = std::move(menu.instance);
    m_window = menu.window;
    answers("dismiss", [this](auto) { hide(); });
    answers("resized", [this](auto) {
        // Not from inside what Slint is still working out.
        slint::Timer::single_shot(0ms, [this] { refit(); });
    });
    m_window->setOnHidden([this] {
        closed();
        rest();
    });
    made();
    (*m_instance)->show(); // prepared, not shown
    log::info("{} panel: made in {} ms", m_source,
              std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - from)
                  .count());
    return true;
}

bool BarPanel::toggle(const slint::interpreter::ComponentInstance& bar, void* barWindow,
                      std::string_view page)
{
    const bool same = page == m_page;
    if (std::exchange(m_waiting, false))
    {
        m_wait.stop();
        closed();
        rest();
        if (same)
        {
            return true; // clicked twice
        }
    }
    if (shown())
    {
        if (same)
        {
            hide();
        }
        else
        {
            m_page = page;
            turned(page);
        }
        return true;
    }
    if (same && m_window != nullptr && m_window->closedByThisClick())
    {
        return true; // the button went down with the panel open: that closed it
    }
    const PanelAnchor anchor = anchorOf(barWindow);
    if (anchor.bar.empty() || !ensure())
    {
        return false;
    }
    m_anchor = anchor;
    m_bar = barWindow;
    m_page = page;
    m_look = lookOf(bar);
    wear(ui(), m_look, kRadius);
    const domain::Color on = inkOver({m_look.accent.red(), m_look.accent.green(), m_look.accent.blue(), 255});
    set("on", Value(slint::Brush(slint::Color::from_rgb_uint8(on.r, on.g, on.b))));
    // All the height there is on its side of the bar.
    const bool across = m_look.edge == domain::BarPosition::Left || m_look.edge == domain::BarPosition::Right;
    const std::int32_t room = across ? anchor.work.height()
                              : m_look.edge == domain::BarPosition::Bottom
                                  ? anchor.bar.top - anchor.work.top
                                  : anchor.work.bottom - anchor.bar.bottom;
    set("room", Value(std::max(200.0, (room / anchor.scale) - (2 * kGap))));
    turned(page);
    opening();
    m_waiting = true;
    m_asked = std::chrono::steady_clock::now();
    if (ready())
    {
        show();
        return true;
    }
    m_wait.start(slint::TimerMode::Repeated, 12ms, [this] {
        if (ready() || std::chrono::steady_clock::now() - m_asked > kPatience)
        {
            show();
        }
    });
    return true;
}

void BarPanel::show()
{
    m_wait.stop();
    m_waiting = false;
    m_window->settle();
    MenuPlace place;
    place.rect = wanted();
    place.scale = m_anchor.scale;
    place.from = m_look.edge;
    place.radius = kRadius;
    m_window->showAt(place, IsWindow(static_cast<HWND>(m_bar)) != FALSE ? m_bar : nullptr);
    ui().invoke("listen", {}); // the keyboard: Esc
    refit();                   // rows are made when they are first drawn
}

bar::Rect BarPanel::wanted() const
{
    return panelRect(m_look.edge, m_anchor.bar, m_anchor.work, m_anchor.x, m_anchor.y,
                     pixelsOf(ui(), "want-width", m_anchor.scale),
                     pixelsOf(ui(), "want-height", m_anchor.scale),
                     static_cast<std::int32_t>(std::lround(kGap * m_anchor.scale)));
}

void BarPanel::refit()
{
    if (shown())
    {
        m_window->moveTo(wanted());
    }
}

void BarPanel::rowsChanged()
{
    // Somebody has to walk through them for them to be there: not from inside a click Slint is still handing
    // out, nor in the middle of a drag, which it would end.
    slint::Timer::single_shot(0ms, [this] {
        if (shown() && GetKeyState(VK_LBUTTON) >= 0)
        {
            m_window->settle();
            refit();
        }
    });
}

void BarPanel::hide()
{
    if (m_window != nullptr)
    {
        m_window->hide();
    }
}

void BarPanel::rest()
{
    m_rest.start(slint::TimerMode::SingleShot, kRestsAfter, [this] {
        if (shown() || m_waiting || !m_instance)
        {
            return;
        }
        forgotten();
        (*m_instance)->hide();
        m_window = nullptr;
        m_instance.reset();
        giveBackMemory();
        log::info("{} panel: given back", m_source);
    });
}

void BarPanel::shutdown()
{
    m_wait.stop();
    m_rest.stop();
    if (m_waiting || shown())
    {
        m_waiting = false;
        closed();
    }
    if (m_instance)
    {
        m_window->setOnHidden({});
        forgotten();
        (*m_instance)->hide();
        m_window = nullptr;
        m_instance.reset();
    }
}

} // namespace rmw::barapp
