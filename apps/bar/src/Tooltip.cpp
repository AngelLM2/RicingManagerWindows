#include "Tooltip.hpp"

#include "BarWindow.hpp"
#include "EmbeddedUi.hpp"

#include "rmw/base/Utf.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;
using namespace std::chrono_literals;

constexpr auto kTipDelay = 420ms;
constexpr auto kNextDelay = 40ms; // another tip was just there
constexpr auto kJustThere = 600ms;
constexpr double kGap = 9.0; // from the bar, logical pixels
constexpr double kFromCursor = 14.0;
constexpr std::size_t kMaxText = 480;

} // namespace

Tooltip& Tooltip::instance()
{
    static Tooltip tip;
    return tip;
}

void Tooltip::setLook(const PanelLook& look)
{
    m_look = look;
    if (m_instance)
    {
        wear(**m_instance, m_look, std::min(m_look.radius, 9.0));
    }
}

void Tooltip::rest(std::function<std::string()> text, std::function<void()> shown)
{
    if (!m_timer)
    {
        m_timer = std::make_unique<slint::Timer>();
    }
    const bool next = (m_window != nullptr && m_window->shown()) ||
                      std::chrono::steady_clock::now() - m_hiddenAt < kJustThere;
    m_timer->start(slint::TimerMode::SingleShot, next ? kNextDelay : kTipDelay,
                   [this, text = std::move(text), shown = std::move(shown)] {
                       if (std::string words = text(); !words.empty() && show(std::move(words)) && shown)
                       {
                           shown();
                       }
                   });
}

void Tooltip::tell(std::string text)
{
    if (m_timer)
    {
        m_timer->stop();
    }
    if (!text.empty())
    {
        show(std::move(text));
    }
}

bool Tooltip::show(std::string text)
{
    if (!ensure())
    {
        return false;
    }
    std::erase(text, '\r'); // apps write Windows' line ends
    text.resize(utf8Prefix(text, kMaxText).size());
    auto& instance = *m_instance;
    instance->set_property("text", Value(slint::SharedString(text)));

    POINT cursor{};
    GetCursorPos(&cursor);
    HWND under = WindowFromPoint(cursor);
    PanelAnchor anchor = anchorOf(under);
    if (anchor.bar.empty() || MenuWindow::openAwayFrom(under))
    {
        return false;
    }
    domain::BarPosition edge = m_look.edge;
    double gap = kGap;
    if (const auto bar = BarWindow::edgeOf(under))
    {
        edge = *bar;
    }
    else
    {
        // Over a panel: next to the mouse, on the side with more room.
        edge = cursor.y > (anchor.work.top + anchor.work.bottom) / 2 ? domain::BarPosition::Bottom
                                                                     : domain::BarPosition::Top;
        anchor.bar = {cursor.x, cursor.y, cursor.x + 1, cursor.y + 1};
        gap = kFromCursor;
    }
    MenuPlace place;
    place.scale = anchor.scale;
    place.rect = panelRect(edge, anchor.bar, anchor.work, anchor.x, anchor.y,
                           pixelsOf(*instance, "want-width", anchor.scale),
                           pixelsOf(*instance, "want-height", anchor.scale),
                           static_cast<std::int32_t>(std::lround(gap * anchor.scale)));
    place.from = edge;
    place.radius = std::min(m_look.radius, 9.0);
    m_window->showAt(place);
    return true;
}

void Tooltip::hide()
{
    if (m_timer)
    {
        m_timer->stop();
    }
    if (m_window != nullptr && m_window->shown())
    {
        m_hiddenAt = std::chrono::steady_clock::now();
        m_window->hide();
    }
}

void Tooltip::shutdown()
{
    m_timer.reset();
    if (m_instance)
    {
        (*m_instance)->hide();
    }
    m_instance.reset();
    m_window = nullptr;
}

bool Tooltip::ensure()
{
    if (m_instance)
    {
        return true;
    }
    Menu made = makeMenu(std::string(uiSource("tip")), "tip", MenuWindow::Kind::Tip);
    if (made.window == nullptr)
    {
        return false;
    }
    m_instance = std::move(made.instance);
    m_window = made.window;
    (*m_instance)->show(); // prepared, not shown
    setLook(m_look);
    return true;
}

} // namespace rmw::barapp
