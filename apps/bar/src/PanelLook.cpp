#include "PanelLook.hpp"

#include <windows.h>

#include <shellscalingapi.h>

#include <algorithm>
#include <string_view>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

slint::Color colorOf(const BuiltUi& bar, const char* property, slint::Color otherwise)
{
    const auto value = bar.get_property(property);
    const auto brush = value ? value->to_brush() : std::nullopt;
    return brush ? brush->color() : otherwise;
}

domain::BarPosition edgeOf(std::string_view name) noexcept
{
    return name == "top"     ? domain::BarPosition::Top
           : name == "left"  ? domain::BarPosition::Left
           : name == "right" ? domain::BarPosition::Right
                             : domain::BarPosition::Bottom;
}

bar::Rect fromRect(const RECT& rect) noexcept
{
    return {rect.left, rect.top, rect.right, rect.bottom};
}

} // namespace

PanelLook lookOf(const BuiltUi& bar)
{
    PanelLook look;
    // The bar's color, whatever shows through the bar: words over any window must be read.
    look.tint =
        colorOf(bar, "bar-background", slint::Color::from_rgb_uint8(0x20, 0x20, 0x20)).with_alpha(1.0F);
    look.foreground = colorOf(bar, "bar-foreground", slint::Color::from_rgb_uint8(0xF3, 0xF3, 0xF3));
    look.accent = colorOf(bar, "bar-accent", slint::Color::from_rgb_uint8(0x60, 0xCD, 0xFF));
    if (const auto radius = bar.get_property("bar-radius"))
    {
        look.radius = std::clamp(radius->to_number().value_or(0.0), 10.0, 18.0);
    }
    if (const auto edge = bar.get_property("bar-edge"))
    {
        if (const auto name = edge->to_string())
        {
            look.edge = edgeOf(std::string_view(*name));
        }
    }
    return look;
}

void wear(const BuiltUi& panel, const PanelLook& look, double radius)
{
    const auto set = [&panel](const char* name, const Value& value) {
        if (panel.has(name))
        {
            panel.set_property(name, value);
        }
    };
    set("tint", Value(slint::Brush(look.tint)));
    set("foreground", Value(slint::Brush(look.foreground)));
    set("accent", Value(slint::Brush(look.accent)));
    set("radius", Value(radius));
}

bar::Rect panelRect(domain::BarPosition edge, const bar::Rect& barRect, const bar::Rect& work,
                    std::int32_t atX, std::int32_t atY, std::int32_t width, std::int32_t height,
                    std::int32_t gap) noexcept
{
    // Never larger than the room there is: what it has more of scrolls inside (RmwScroll).
    if (!work.empty())
    {
        width = std::min(width, std::max(1, work.width() - (2 * gap)));
        height = std::min(height, std::max(1, work.height() - (2 * gap)));
    }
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
        rect.top = along(rect.top, work.top + gap, work.bottom - gap, height);
        break;
    case domain::BarPosition::Left:
    case domain::BarPosition::Right:
        rect.top = along(atY - (height / 2), work.top + gap, work.bottom - gap, height);
        rect.left = edge == domain::BarPosition::Right ? barRect.left - gap - width : barRect.right + gap;
        rect.left = along(rect.left, work.left + gap, work.right - gap, width);
        break;
    }
    rect.right = rect.left + width;
    rect.bottom = rect.top + height;
    return rect;
}

PanelAnchor anchorAtMouse(domain::BarPosition& edge)
{
    PanelAnchor anchor;
    POINT cursor{};
    GetCursorPos(&cursor);
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(monitor, &info);
    UINT dpiX = 96;
    UINT dpiY = 96;
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    anchor.x = cursor.x;
    anchor.y = cursor.y;
    anchor.bar = {cursor.x, cursor.y, cursor.x + 1, cursor.y + 1};
    anchor.work = fromRect(info.rcWork);
    anchor.scale = dpiX / 96.0;
    edge = cursor.y > (info.rcWork.top + info.rcWork.bottom) / 2 ? domain::BarPosition::Bottom
                                                                 : domain::BarPosition::Top;
    return anchor;
}

PanelAnchor anchorOf(void* barWindow)
{
    PanelAnchor anchor;
    auto* const window = static_cast<HWND>(barWindow);
    RECT bounds{};
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    POINT cursor{};
    GetCursorPos(&cursor);
    anchor.x = cursor.x;
    anchor.y = cursor.y;
    if (window == nullptr || GetWindowRect(window, &bounds) == FALSE ||
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) == FALSE)
    {
        return anchor;
    }
    anchor.bar = fromRect(bounds);
    anchor.work = fromRect(monitor.rcWork);
    anchor.scale = GetDpiForWindow(window) / 96.0;
    return anchor;
}

} // namespace rmw::barapp
