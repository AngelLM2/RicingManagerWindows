#include "Widgets.hpp"

#include "DockWidget.hpp"
#include "EmbeddedUi.hpp"
#include "MediaWidget.hpp"
#include "Panels.hpp"
#include "SystemWidgets.hpp"
#include "Tooltip.hpp"
#include "TrayWidget.hpp"
#include "WindowList.hpp"
#include "WorkspacesWidget.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Apps.hpp"
#include "rmw/platform/NativeTaskbar.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <iterator>
#include <optional>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr std::size_t kMaxText = 64;

// "E8D6" (a code point of Segoe Fluent Icons) as the character; anything else as written, short.
std::string glyphOf(std::string_view text)
{
    if (text.size() >= 4 && text.size() <= 5 && std::ranges::all_of(text, [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        }))
    {
        const auto code = static_cast<std::uint32_t>(std::stoul(std::string(text), nullptr, 16));
        std::string out;
        if (code < 0x10000)
        {
            out += static_cast<char>(0xE0U | (code >> 12U));
            out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (code & 0x3FU));
        }
        else
        {
            out += static_cast<char>(0xF0U | (code >> 18U));
            out += static_cast<char>(0x80U | ((code >> 12U) & 0x3FU));
            out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (code & 0x3FU));
        }
        return code >= 0x1000 && code <= 0x10FFFF && (code < 0xD800 || code > 0xDFFF) ? out : std::string();
    }
    return std::string(utf8Prefix(text, 16));
}

// Windows' icon font: Windows 11's, or the one Windows 10 has (the same code points, mostly).
const slint::SharedString& glyphFont()
{
    static const slint::SharedString font = [] {
        LOGFONTW wanted{};
        wanted.lfCharSet = DEFAULT_CHARSET;
        constexpr std::wstring_view kNew = L"Segoe Fluent Icons";
        std::ranges::copy(kNew, std::begin(wanted.lfFaceName));
        bool found = false;
        HDC screen = GetDC(nullptr);
        EnumFontFamiliesExW(
            screen, &wanted,
            [](const LOGFONTW*, const TEXTMETRICW*, DWORD, LPARAM there) -> int {
                *reinterpret_cast<bool*>(there) = true; // NOLINT(performance-no-int-to-ptr)
                return 0;
            },
            reinterpret_cast<LPARAM>(&found), 0);
        ReleaseDC(nullptr, screen);
        return slint::SharedString(found ? "Segoe Fluent Icons" : "Segoe MDL2 Assets");
    }();
    return font;
}

class TextProvider final : public Provider
{
public:
    TextProvider(const bar::Slot& slot, const Instance& instance)
        : m_opens(utf8Prefix(settingString(*slot.item, "opens", ""), kMaxText * 4))
    {
        // Cut between characters: 22 Japanese ones are 66 bytes, and half of one aborts Slint (and the bar).
        const std::string text(utf8Prefix(settingString(*slot.item, "text", ""), kMaxText));
        instance->set_property(slot.prefix + "-text", Value(slint::SharedString(text)));
        instance->set_property(slot.prefix + "-glyph",
                               Value(slint::SharedString(glyphOf(settingString(*slot.item, "glyph", "")))));
        instance->set_property(slot.prefix + "-glyph-font", Value(glyphFont()));
        if (auto color = domain::Color::parse(settingString(*slot.item, "color", "")))
        {
            instance->set_property(slot.prefix + "-tint", Value(slint::Color::from_argb_uint8(
                                                              color->a, color->r, color->g, color->b)));
            instance->set_property(slot.prefix + "-tinted", Value(true));
        }
        instance->set_property(slot.prefix + "-clickable", Value(!m_opens.empty()));
        instance->set_callback(slot.prefix + "-clicked", [this](std::span<const Value>) {
            // Only an app the Start menu lists (the rice is not trusted to run anything else).
            platform::launchAppInBackground(m_opens, "bar: text");
            return Value();
        });
    }

private:
    std::string m_opens;
};

constexpr std::size_t kMaxClockFormat = 64;

// The names of the days and the months in the language the app speaks: Windows' own locale when it is of that
// language (with its order of day and month), else the usual one of ours.
const wchar_t* dateLocale() noexcept
{
    static const bool windowsIs = [] {
        std::array<wchar_t, LOCALE_NAME_MAX_LENGTH> name{};
        GetUserDefaultLocaleName(name.data(), static_cast<int>(name.size()));
        return std::wstring_view(name.data()).starts_with(L"pt");
    }();
    return portuguese() == windowsIs ? LOCALE_NAME_USER_DEFAULT : portuguese() ? L"pt-BR" : L"en-US";
}

std::string localized(const SYSTEMTIME& time, const wchar_t* picture)
{
    std::array<wchar_t, 64> text{};
    if (GetDateFormatEx(dateLocale(), 0, &time, picture, text.data(), static_cast<int>(text.size()),
                        nullptr) == 0)
    {
        return {};
    }
    return utf16To8Lossy(text.data());
}

// "dom, 27 dez": the short names some languages end in a dot read better without it.
std::string shortName(const SYSTEMTIME& time, const wchar_t* picture)
{
    std::string name = localized(time, picture);
    if (name.ends_with('.'))
    {
        name.pop_back();
    }
    return name;
}

std::string longDate()
{
    std::array<wchar_t, 128> text{};
    if (GetDateFormatEx(dateLocale(), DATE_LONGDATE, nullptr, nullptr, text.data(),
                        static_cast<int>(text.size()), nullptr) == 0)
    {
        return {};
    }
    return utf16To8Lossy(text.data());
}

bool g_portuguese = false;           // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): UI thread
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): UI thread
domain::StartButton g_startButton = domain::StartButton::Face;
std::function<bool()> g_startOpener; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): UI thread
// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables): UI thread
std::function<void(const Instance&, std::size_t, std::size_t, ItemEdit)> g_itemEditor;

class StartProvider final : public Provider
{
public:
    StartProvider(const bar::Slot& slot, const Instance& instance)
    {
        // What the person chose, unless the look has an icon of its own there.
        std::string icon = settingString(*slot.item, "icon", "");
        if (icon.empty() || icon == "face")
        {
            icon = g_startButton == domain::StartButton::Tiles    ? "tiles"
                   : g_startButton == domain::StartButton::Letter ? "mira"
                                                                  : "face";
        }
        instance->set_property(slot.prefix + "-icon", Value(slint::SharedString(icon)));
        instance->set_callback(slot.prefix + "-clicked", [](std::span<const Value>) {
            if (g_startOpener && g_startOpener())
            {
                return Value(); // ours (M11)
            }
            // Opens Start; works with the native taskbar hidden (ADR-0003).
            if (auto* const tray = static_cast<HWND>(platform::nativeTrayWindow()))
            {
                PostMessageW(tray, WM_SYSCOMMAND, SC_TASKLIST, 0);
            }
            return Value();
        });
    }
};

// The time, and the day after it: "23:47  dom, 27 dez" on a thick bar, "27 dez" on a thin one, unless the
// rice says otherwise (date = "": none) or its format says the day already. A bar at a side of the screen
// shows the time a part a line.
class ClockProvider final : public Provider
{
public:
    ClockProvider(const bar::Slot& slot, const Instance& instance)
        : m_prefix(slot.prefix)
        , m_format(utf8Prefix(settingString(*slot.item, "format", "%H:%M"), kMaxClockFormat))
        , m_instance(instance)
    {
        const auto thickness = instance->get_property("bar-thickness");
        const bool thick = thickness && thickness->to_number().value_or(0.0) > kThickBar;
        const bool saysTheDay = std::ranges::any_of(
            std::array{"%d", "%m", "%y", "%Y", "%a", "%A", "%b", "%B"},
            [this](const char* part) { return m_format.find(part) != std::string::npos; });
        m_dateFormat = std::string(utf8Prefix(settingString(*slot.item, "date",
                                                            saysTheDay ? ""
                                                            : thick    ? "%a, %d %b"
                                                                       : "%d %b"),
                                              kMaxClockFormat));
        instance->set_callback(slot.prefix + "-clicked", [this](std::span<const Value>) {
            Tooltip::instance().hide();
            if (const auto there = m_instance.lock(); there && openPanel(PanelPage::Calendar, there))
            {
                return Value();
            }
            // Calendar and notifications.
            platform::openInBackground(L"ms-actioncenter:", "bar: clock");
            return Value();
        });
        instance->set_callback(slot.prefix + "-hover", [](std::span<const Value> arguments) {
            if (!arguments.empty() && arguments[0].to_bool().value_or(false))
            {
                Tooltip::instance().rest(&longDate);
            }
            else
            {
                Tooltip::instance().hide();
            }
            return Value();
        });
        update();
        m_timer.start(slint::TimerMode::Repeated, std::chrono::seconds(1), [this] { update(); });
    }

private:
    static constexpr double kThickBar = 38.0;

    void update()
    {
        std::string text = formatClock(m_format);
        std::string date = m_dateFormat.empty() ? std::string() : formatClock(m_dateFormat);
        if (text == m_shown && date == m_shownDate)
        {
            return;
        }
        if (auto instance = m_instance.lock())
        {
            instance->set_property(m_prefix + "-text", Value(slint::SharedString(text)));
            instance->set_property(m_prefix + "-date", Value(slint::SharedString(date)));
            auto parts = std::make_shared<slint::VectorModel<Value>>();
            for (std::size_t from = 0; from <= text.size();)
            {
                const std::size_t to = std::min(text.find_first_of(": ", from), text.size());
                if (to > from)
                {
                    parts->push_back(
                        Value(slint::SharedString(std::string_view(text).substr(from, to - from))));
                }
                from = to + 1;
            }
            instance->set_rows(m_prefix + "-parts", parts);
        }
        m_shown = std::move(text);
        m_shownDate = std::move(date);
    }

    std::string m_prefix;
    std::string m_format;
    std::string m_dateFormat;
    std::string m_shown;
    std::string m_shownDate;
    std::weak_ptr<BuiltUi> m_instance;
    slint::Timer m_timer; // last: stops before what it uses goes away
};

} // namespace

void useBarFont(slint::Window& window)
{
    static bool done = false;
    if (std::exchange(done, true))
    {
        return;
    }
    const auto font = barFont();
    if (const auto problem = window.window_handle().register_font_from_data(font.data(), font.size()))
    {
        log::warn("bar: the font does not load ({}); Windows' is used", std::string_view(*problem));
    }
}

void setPortuguese(bool on) noexcept
{
    g_portuguese = on;
}

bool portuguese() noexcept
{
    return g_portuguese;
}

void setStartButton(domain::StartButton button) noexcept
{
    g_startButton = button;
}

bool characterShown() noexcept
{
    return g_startButton == domain::StartButton::Face;
}

void setStartOpener(std::function<bool()> opener)
{
    g_startOpener = std::move(opener);
}

void setItemEditor(std::function<void(const Instance&, std::size_t, std::size_t, ItemEdit)> editor)
{
    g_itemEditor = std::move(editor);
}

void editItem(const Instance& instance, std::size_t zone, std::size_t index, ItemEdit how)
{
    if (g_itemEditor)
    {
        g_itemEditor(instance, zone, index, std::move(how));
    }
}

void setSetting(domain::BarItem& item, std::string_view key, domain::Value value)
{
    auto* settings = std::get_if<domain::Value::Table>(&item.config.data);
    if (settings == nullptr)
    {
        item.config.data = domain::Value::Table{};
        settings = std::get_if<domain::Value::Table>(&item.config.data);
    }
    const auto known = std::ranges::find(*settings, key, &domain::ValueMember::key);
    if (known != settings->end())
    {
        known->value = std::move(value);
    }
    else
    {
        settings->push_back({std::string(key), std::move(value)});
        std::ranges::sort(*settings, {}, &domain::ValueMember::key); // as TOML gives them back
    }
}

std::string settingString(const domain::BarItem& item, std::string_view key, std::string_view fallback)
{
    const domain::Value* value = item.config.find(key);
    const auto* text = value != nullptr ? std::get_if<std::string>(&value->data) : nullptr;
    return text != nullptr ? *text : std::string(fallback);
}

std::size_t firstHidden(std::span<const slint::interpreter::Value> arguments, std::size_t count)
{
    const auto number = arguments.empty() ? std::nullopt : arguments[0].to_number();
    return number && *number >= 0 && *number < static_cast<double>(count) ? static_cast<std::size_t>(*number)
                                                                         : count;
}

bool settingBool(const domain::BarItem& item, std::string_view key, bool fallback)
{
    const domain::Value* value = item.config.find(key);
    const auto* flag = value != nullptr ? std::get_if<bool>(&value->data) : nullptr;
    return flag != nullptr ? *flag : fallback;
}

slint::Image imageFromPixels(const providers::IconPixels& pixels)
{
    if (pixels.empty() || pixels.width <= 0 || pixels.height <= 0)
    {
        return {};
    }
    slint::SharedPixelBuffer<slint::Rgba8Pixel> buffer(static_cast<std::uint32_t>(pixels.width),
                                                       static_cast<std::uint32_t>(pixels.height));
    auto* out = buffer.begin();
    const std::size_t count = std::min(pixels.rgba.size() / 4, static_cast<std::size_t>(pixels.width) *
                                                                   static_cast<std::size_t>(pixels.height));
    for (std::size_t i = 0; i < count; ++i)
    {
        out[i] = slint::Rgba8Pixel{pixels.rgba[(i * 4) + 0], pixels.rgba[(i * 4) + 1],
                                   pixels.rgba[(i * 4) + 2], pixels.rgba[(i * 4) + 3]};
    }
    return {buffer};
}

std::unique_ptr<Provider> makeProvider(const bar::Slot& slot, const Instance& instance)
{
    if (auto system = makeSystemProvider(slot, instance))
    {
        return system;
    }
    if (slot.kind->id == "start")
    {
        return std::make_unique<StartProvider>(slot, instance);
    }
    if (slot.kind->id == "clock")
    {
        return std::make_unique<ClockProvider>(slot, instance);
    }
    if (slot.kind->id == "windows")
    {
        return makeWindowListProvider(slot, instance);
    }
    if (slot.kind->id == "media")
    {
        return makeMediaProvider(slot, instance);
    }
    if (slot.kind->id == "tray")
    {
        return makeTrayProvider(slot, instance);
    }
    if (slot.kind->id == "text")
    {
        return std::make_unique<TextProvider>(slot, instance);
    }
    if (slot.kind->id == "dock")
    {
        return makeDockProvider(slot, instance);
    }
    if (slot.kind->id == "workspaces")
    {
        return makeWorkspacesProvider(slot, instance);
    }
    return nullptr;
}

std::string formatClock(std::string_view format)
{
    SYSTEMTIME now{};
    GetLocalTime(&now);
    std::string text;
    for (std::size_t i = 0; i < format.size(); ++i)
    {
        if (format[i] != '%' || i + 1 == format.size())
        {
            text += format[i];
            continue;
        }
        const char conversion = format[++i];
        switch (conversion)
        {
        case 'H':
            text += std::format("{:02}", now.wHour);
            break;
        case 'I':
            text += std::format("{:02}", now.wHour % 12 == 0 ? 12 : now.wHour % 12);
            break;
        case 'M':
            text += std::format("{:02}", now.wMinute);
            break;
        case 'S':
            text += std::format("{:02}", now.wSecond);
            break;
        case 'p':
            text += now.wHour < 12 ? "AM" : "PM";
            break;
        case 'd':
            text += std::format("{:02}", now.wDay);
            break;
        case 'm':
            text += std::format("{:02}", now.wMonth);
            break;
        case 'y':
            text += std::format("{:02}", now.wYear % 100);
            break;
        case 'Y':
            text += std::format("{}", now.wYear);
            break;
        case 'a':
            text += shortName(now, L"ddd");
            break;
        case 'A':
            text += localized(now, L"dddd");
            break;
        case 'b':
            text += shortName(now, L"MMM");
            break;
        case 'B':
            text += localized(now, L"MMMM");
            break;
        case '%':
            text += '%';
            break;
        default:
            text += '%';
            text += conversion;
            break;
        }
    }
    return text;
}

} // namespace rmw::barapp
