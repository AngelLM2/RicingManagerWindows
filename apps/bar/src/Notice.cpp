#include "Notice.hpp"

#include "ScreenWatch.hpp"
#include "Widgets.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/updates/Updates.hpp"

#include <windows.h>

#include <shellapi.h>

#include <shellscalingapi.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace rmw::barapp
{
namespace
{

using namespace std::chrono_literals;
using slint::interpreter::Value;

constexpr double kGap = 16.0;    // from the corner, logical pixels
constexpr auto kLooks = 1500ms;  // how often it sees whether it may show
constexpr auto kStays = 90s;     // with somebody there and nobody touching it
constexpr DWORD kThere = 40'000; // milliseconds since the last key or move: somebody is there

Value text(std::string_view words)
{
    return Value(slint::SharedString(words));
}

bool somebodyThere() noexcept
{
    LASTINPUTINFO last{};
    last.cbSize = sizeof(last);
    return GetLastInputInfo(&last) != FALSE && GetTickCount() - last.dwTime < kThere;
}

} // namespace

Notice::Notice(Events events)
    : m_events(std::move(events))
{
}

Notice::~Notice()
{
    if (m_instance)
    {
        m_instance->hide();
    }
}

void Notice::tell(const std::optional<bar::UpdateNotice>& notice)
{
    if (notice == m_notice || (notice && notice == m_answered))
    {
        return;
    }
    m_answered.reset();
    m_notice = notice;
    m_seen = {};
    if (!m_notice)
    {
        m_timer.stop();
        hide();
        return;
    }
    m_looked = std::chrono::steady_clock::now();
    m_timer.start(slint::TimerMode::Repeated, kLooks, [this] { look(); });
}

bool Notice::ensure()
{
    if (m_instance)
    {
        return true;
    }
    Menu made = makeMenu("notice", MenuWindow::Kind::Card);
    if (made.window == nullptr)
    {
        return false;
    }
    m_instance = std::move(made.instance);
    m_window = made.window;
    useBarFont(m_window->window()); // it may be all there is of ours on the screen
    m_instance->set_callback("act", [this](std::span<const Value> arguments) {
        const auto what = arguments.empty() ? std::nullopt : arguments[0].to_string();
        const std::string asked(what ? std::string_view(*what) : std::string_view());
        if (!m_notice)
        {
            return Value();
        }
        if (asked == "news" || (asked == "do" && m_notice->arrived))
        {
            const std::wstring page = utf8To16Lossy(updates::releasePage(m_notice->version));
            ShellExecuteW(nullptr, L"open", page.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            if (asked == "news")
            {
                return Value(); // and it stays, to be answered
            }
        }
        const bool install = asked == "do" && !m_notice->arrived;
        m_answered = std::exchange(m_notice, std::nullopt);
        m_timer.stop();
        hide();
        install ? m_events.install() : m_events.later();
        return Value();
    });
    m_instance->show(); // prepared, not shown
    return true;
}

void Notice::look()
{
    const auto now = std::chrono::steady_clock::now();
    const auto passed = now - std::exchange(m_looked, now);
    const HMONITOR monitor = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    const bool there = somebodyThere();
    if (fullscreenOn(monitor))
    {
        hide();
        return;
    }
    if (m_window == nullptr || !m_window->shown())
    {
        if (there)
        {
            show();
        }
        return;
    }
    POINT mouse{};
    GetCursorPos(&mouse);
    const bool touched =
        mouse.x >= m_rect.left && mouse.x < m_rect.right && mouse.y >= m_rect.top && mouse.y < m_rect.bottom;
    m_seen += there && !touched ? passed : std::chrono::steady_clock::duration{};
    if (m_seen > kStays)
    {
        log::info("notice: nobody answered; another day");
        m_answered = std::exchange(m_notice, std::nullopt);
        m_timer.stop();
        hide();
        m_events.later();
    }
}

void Notice::show()
{
    if (!m_notice || !ensure())
    {
        return;
    }
    const bool pt = portuguese();
    const std::string& version = m_notice->version;
    const PanelLook look = m_events.look();
    const double radius = std::clamp(look.radius, 14.0, 20.0);
    wear(*m_instance, look, radius);
    const double bright =
        (0.299 * look.accent.red()) + (0.587 * look.accent.green()) + (0.114 * look.accent.blue());
    m_instance->set_property(
        "on", Value(slint::Brush(bright > 150.0 ? slint::Color::from_rgb_uint8(0, 0, 0)
                                                : slint::Color::from_rgb_uint8(255, 255, 255))));
    if (m_notice->arrived)
    {
        m_instance->set_property("sign", text("check"));
        m_instance->set_property("heading", text(pt ? std::format("Atualizado para a vers\u00E3o {}", version)
                                                    : std::format("Updated to version {}", version)));
        m_instance->set_property("words", text(pt ? "Seu visual e suas escolhas continuam como estavam."
                                                  : "Your look and your choices are as they were."));
        m_instance->set_property("does", text(pt ? "Ver o que mudou" : "See what is new"));
        m_instance->set_property("later", text(pt ? "Ok" : "OK"));
        m_instance->set_property("news", text(""));
    }
    else
    {
        m_instance->set_property("sign", text("download"));
        m_instance->set_property("heading",
                                 text(pt ? std::format("A vers\u00E3o {} est\u00E1 pronta", version)
                                         : std::format("Version {} is ready", version)));
        m_instance->set_property(
            "words",
            text(m_notice->itself
                     ? (pt ? "Ela entra sozinha quando voc\u00EA ficar um pouco longe do PC, ou agora: leva "
                             "um instante."
                           : "It goes in by itself when you are away for a while, or now: it takes a moment.")
                     : (pt ? "Leva um instante: o Ricing Manager fecha e volta sozinho, como estava."
                           : "It takes a moment: Ricing Manager closes and comes back by itself, as it "
                             "was.")));
        m_instance->set_property("does", text(pt ? "Atualizar agora" : "Update now"));
        m_instance->set_property("later", text(pt ? "Depois" : "Later"));
        m_instance->set_property("news", text(pt ? "O que muda" : "What is new"));
    }
    m_window->settle();
    const HMONITOR monitor = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(monitor, &info);
    UINT dpiX = 96;
    UINT dpiY = 96;
    if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)))
    {
        dpiX = 96;
    }
    const double scale = dpiX / 96.0;
    const std::int32_t width = pixelsOf(*m_instance, "want-width", scale);
    const std::int32_t height = pixelsOf(*m_instance, "want-height", scale);
    const auto gap = static_cast<std::int32_t>(std::lround(kGap * scale));
    m_rect = {info.rcWork.right - gap - width, info.rcWork.bottom - gap - height, info.rcWork.right - gap,
              info.rcWork.bottom - gap};
    MenuPlace place;
    place.rect = m_rect;
    place.scale = scale;
    place.from = domain::BarPosition::Bottom;
    place.radius = radius;
    m_window->showAt(place);
    log::info("notice: {} {}", version, m_notice->arrived ? "has come" : "is ready");
}

void Notice::hide()
{
    if (m_window != nullptr)
    {
        m_window->hide();
        m_window->letGo();
    }
}

} // namespace rmw::barapp
