#include "TrayPanel.hpp"

#include "EmbeddedUi.hpp"
#include "WidgetKinds.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr double kGap = 8.0;                                  // from the bar, logical px
constexpr auto kReopenGuard = std::chrono::milliseconds(300); // the click on the chevron that closed it
constexpr float kTint = 0.97F;

domain::BarPosition edgeOf(std::string_view name) noexcept
{
    return name == "top"     ? domain::BarPosition::Top
           : name == "left"  ? domain::BarPosition::Left
           : name == "right" ? domain::BarPosition::Right
                             : domain::BarPosition::Bottom;
}

} // namespace

bar::Rect trayPanelRect(domain::BarPosition edge, const bar::Rect& barRect, const bar::Rect& work,
                        std::int32_t atX, std::int32_t atY, std::int32_t width, std::int32_t height,
                        std::int32_t gap) noexcept
{
    // A panel larger than the screen starts at its first corner.
    const auto along = [](std::int32_t wanted, std::int32_t from, std::int32_t to, std::int32_t side) {
        return std::max(from, std::min(wanted, to - side));
    };
    bar::Rect rect;
    switch (edge)
    {
    case domain::BarPosition::Bottom:
    case domain::BarPosition::Top:
        rect.left = along(atX - (width / 2), work.left + gap, work.right - gap, width);
        rect.top = edge == domain::BarPosition::Bottom ? barRect.top - gap - height : barRect.bottom + gap;
        rect.top = along(rect.top, work.top, work.bottom, height);
        break;
    case domain::BarPosition::Left:
    case domain::BarPosition::Right:
        rect.top = along(atY - (height / 2), work.top + gap, work.bottom - gap, height);
        rect.left = edge == domain::BarPosition::Right ? barRect.left - gap - width : barRect.right + gap;
        rect.left = along(rect.left, work.left, work.right, width);
        break;
    }
    rect.right = rect.left + width;
    rect.bottom = rect.top + height;
    return rect;
}

std::unique_ptr<TrayPanel> TrayPanel::create(Events events)
{
    Menu made = makeMenu(std::string(builtinSources()) + std::string(trayPanelSource()), "tray panel");
    if (made.window == nullptr)
    {
        return nullptr;
    }
    std::unique_ptr<TrayPanel> panel(new TrayPanel());
    panel->m_instance = std::move(made.instance);
    panel->m_window = made.window;
    panel->m_events = std::move(events);
    TrayPanel* self = panel.get();
    auto& instance = *panel->m_instance;
    const bool portuguese = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_PORTUGUESE;
    instance->set_property("heading",
                           Value(slint::SharedString(portuguese ? "Em segundo plano" : "In the background")));
    instance->set_callback("act", [self](std::span<const Value> arguments) {
        const auto index = arguments.size() == 2 ? arguments[0].to_number() : std::nullopt;
        const auto kind = arguments.size() == 2 ? arguments[1].to_number() : std::nullopt;
        if (index && kind && self->m_events.act)
        {
            self->m_events.act(static_cast<int>(*index), static_cast<int>(*kind));
        }
        return Value();
    });
    instance->set_callback("dismiss", [self](std::span<const Value>) {
        self->hide();
        return Value();
    });
    panel->m_window->setOnHidden([self] {
        if (self->m_events.opened)
        {
            self->m_events.opened(false);
        }
    });
    instance->show(); // prepared, not shown: MenuWindow shows it on toggle()
    return panel;
}

TrayPanel::~TrayPanel()
{
    m_events = {};
    if (m_instance)
    {
        (*m_instance)->hide();
    }
}

void TrayPanel::setIcons(const Value& icons)
{
    (*m_instance)->set_property("icons", icons);
}

void TrayPanel::refit()
{
    if (shown())
    {
        place();
    }
}

void TrayPanel::toggle(const slint::interpreter::ComponentInstance& bar, void* barWindow)
{
    if (shown())
    {
        hide();
        return;
    }
    if (barWindow == nullptr || m_window->sinceHidden() < kReopenGuard)
    {
        return;
    }
    auto& instance = *m_instance;
    if (const auto foreground = bar.get_property("bar-foreground"))
    {
        instance->set_property("foreground", *foreground);
    }
    if (const auto background = bar.get_property("bar-background"))
    {
        if (const auto brush = background->to_brush())
        {
            // The bar's color, whatever shows through the bar: words over any window must be read.
            instance->set_property("tint", Value(slint::Brush(brush->color().with_alpha(kTint))));
        }
    }
    if (const auto radius = bar.get_property("bar-radius"))
    {
        instance->set_property("radius", Value(std::clamp(radius->to_number().value_or(0.0), 10.0, 18.0)));
    }
    if (const auto edge = bar.get_property("bar-edge"))
    {
        if (const auto name = edge->to_string())
        {
            m_edge = edgeOf(std::string_view(*name));
        }
    }
    POINT cursor{};
    GetCursorPos(&cursor);
    m_atX = cursor.x;
    m_atY = cursor.y;
    m_bar = barWindow;
    place();
    if (m_events.opened)
    {
        m_events.opened(true);
    }
}

void TrayPanel::place()
{
    auto* const window = static_cast<HWND>(m_bar);
    RECT bounds{};
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetWindowRect(window, &bounds) == FALSE ||
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) == FALSE)
    {
        return;
    }
    const double scale = GetDpiForWindow(window) / 96.0;
    const auto pixels = [&](const char* property) {
        const auto length = (*m_instance)->get_property(property);
        return static_cast<std::int32_t>(
            std::lround((length ? length->to_number().value_or(0.0) : 0.0) * scale));
    };
    const bar::Rect rect = trayPanelRect(
        m_edge, {bounds.left, bounds.top, bounds.right, bounds.bottom},
        {monitor.rcWork.left, monitor.rcWork.top, monitor.rcWork.right, monitor.rcWork.bottom}, m_atX, m_atY,
        pixels("want-width"), pixels("want-height"), static_cast<std::int32_t>(std::lround(kGap * scale)));
    if (shown() && rect == m_rect)
    {
        return; // the same size: only its pictures changed
    }
    m_rect = rect;
    m_window->showAt(rect, scale);
}

void TrayPanel::hide()
{
    m_window->hide();
}

bool TrayPanel::shown() const noexcept
{
    return m_window->shown();
}

} // namespace rmw::barapp
