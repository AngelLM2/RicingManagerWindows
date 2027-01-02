#include "BarApp.hpp"

#include "AskCore.hpp"
#include "Backdrop.hpp"
#include "DockWidget.hpp"
#include "EmbeddedUi.hpp"
#include "Folders.hpp"
#include "Material.hpp"
#include "MenuWindow.hpp"
#include "Offscreen.hpp"
#include "Panels.hpp"
#include "Personal.hpp"
#include "PetFriend.hpp"
#include "PluginPanel.hpp"
#include "PopupMenu.hpp"
#include "Prompt.hpp"
#include "RiceEdits.hpp"
#include "StudyLink.hpp"
#include "Tooltip.hpp"
#include "TrayHost.hpp"
#include "Trim.hpp"
#include "WindowList.hpp"
#include "WorkspacesWidget.hpp"

#include "rmw/bar/Edit.hpp"
#include "rmw/bar/Plan.hpp"
#include "rmw/bar/PluginKeys.hpp"
#include "rmw/base/Limits.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/domain/CursorFiles.hpp"
#include "rmw/domain/Identifiers.hpp"
#include "rmw/domain/MonitorSelector.hpp"
#include "rmw/json/Json.hpp"
#include "rmw/platform/Apps.hpp"
#include "rmw/platform/FileSystem.hpp"
#include "rmw/platform/Pipe.hpp"
#include "rmw/platform/Win32Ports.hpp"
#include "rmw/platform/WindowsVersion.hpp"
#include "rmw/providers/Windows.hpp"

#include <windows.h>

#include <shellscalingapi.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <deque>
#include <format>
#include <iterator>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr const wchar_t* kEventsClass = L"RicingManagerWindows.BarEvents";
constexpr UINT_PTR kRebuildTimer = 1;
constexpr UINT_PTR kRecolorTimer = 2;
constexpr UINT kRecolorDelayMs = 250; // Windows says it several times
constexpr UINT kNoMonitorRetryMs = 3000;
constexpr UINT kRebuildDelayMs = 1500; // displays and Explorer settle first (docs/03 §9)
constexpr UINT kReloadDelayMs = 150;   // a saved plugin file: editors write in bursts
constexpr std::size_t kMaxDevWatches = 16;

// The rice says that the screen has no such part, or no longer says so (domain::Rice::none).
void sayNone(domain::Rice& rice, std::string_view part, bool none)
{
    std::erase(rice.none, part);
    if (none)
    {
        rice.none.emplace_back(part);
    }
}

slint::Color colorOf(const domain::Color& color, double opacity)
{
    const auto alpha = static_cast<std::uint8_t>(std::clamp(color.a * opacity, 0.0, 255.0));
    return slint::Color::from_argb_uint8(alpha, color.r, color.g, color.b);
}

// Windows' light or dark mode: the colors a rice leaves out follow it.
bool systemLight()
{
    DWORD light = 0;
    DWORD size = sizeof(light);
    return RegGetValueW(HKEY_CURRENT_USER, LR"(Software\Microsoft\Windows\CurrentVersion\Themes\Personalize)",
                        L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size) == ERROR_SUCCESS &&
           light != 0;
}

domain::Color tintOf(const domain::BarConfig& bar, bool light)
{
    const auto& ref = bar.background.tint;
    const auto* tint = ref ? std::get_if<domain::Color>(&ref->value) : nullptr;
    return tint != nullptr ? *tint
           : light         ? domain::Color{0xf3, 0xf3, 0xf3, 255}
                           : domain::Color{0x20, 0x20, 0x20, 255};
}

// How much of its color covers what is behind. A solid bar is opaque unless told otherwise; transparent and
// acrylic let what is behind show unless a tint is given; mica is acrylic under a thick tint of the theme
// (DWM's own mica only shows on the focused window, and a bar never has the focus).
double opacityOf(const domain::BarConfig& bar)
{
    const auto& background = bar.background;
    const bool tinted = background.tint && std::holds_alternative<domain::Color>(background.tint->value);
    double opacity = 0.0;
    switch (background.kind)
    {
    case domain::BarBackground::Kind::Solid:
        opacity = 1.0;
        break;
    case domain::BarBackground::Kind::Mica:
        opacity = 0.8;
        break;
    case domain::BarBackground::Kind::Transparent:
    case domain::BarBackground::Kind::Acrylic:
    case domain::BarBackground::Kind::Aero:
        opacity = tinted ? 0.5 : 0.0;
        break;
    case domain::BarBackground::Kind::Crystal:
        return kCrystalShare;
    case domain::BarBackground::Kind::Smoke:
    case domain::BarBackground::Kind::Metal:
    case domain::BarBackground::Kind::Pearl:
        return 1.0; // the material says it
    }
    return background.opacity.value_or(opacity);
}

// What we make the bar's ground of ourselves (Material.hpp); none: Windows blurs what is behind it, or it has
// its color alone.
std::optional<Finish> finishOf(const domain::BarConfig& bar, bool light, double scale)
{
    const auto material = materialOf(bar.background.kind);
    if (!material || blursBehind(bar, platform::isWindows11()))
    {
        return std::nullopt;
    }
    return Finish{*material, tintOf(bar, light), opacityOf(bar), bar.radius * scale, scale};
}

// What the bar draws itself: its color, or, over a ground of ours, nothing (the color still says what the
// menus look like).
slint::Brush backgroundOf(const domain::BarConfig& bar, bool light,
                          const std::optional<domain::Color>& behind)
{
    const auto finish = finishOf(bar, light, 1.0);
    if (!finish)
    {
        return {colorOf(tintOf(bar, light), opacityOf(bar))};
    }
    return {colorOf(finish->material == Material::Glass ? finish->tint
                                                        : groundOf(*finish, behind.value_or(finish->tint)),
                    0.0)};
}

// `behind`: the wallpaper there, on the whole, when it is known.
slint::Color foregroundOf(const domain::BarConfig& bar, bool light,
                          const std::optional<domain::Color>& behind)
{
    const auto* color = bar.foreground ? std::get_if<domain::Color>(&bar.foreground->value) : nullptr;
    const domain::Color ink = color != nullptr ? *color
                              : light          ? domain::Color{0x1b, 0x1b, 0x1b, 255}
                                               : domain::Color{0xf3, 0xf3, 0xf3, 255};
    if (const auto finish = finishOf(bar, light, 1.0); finish && finish->material != Material::Glass)
    {
        // The material may be light where the look is dark: its words are read all the same.
        const domain::Color under = behind.value_or(finish->tint);
        const domain::Color ground = groundOf(readable(*finish, under, ink), under);
        return colorOf(contrastOf(ink, ground) < 3.0 ? inkOver(ground) : ink, 1.0);
    }
    return colorOf(ink, 1.0);
}

// How bright a color reads, 0..1 (WCAG's relative luminance).
double luminance(const domain::Color& color)
{
    const auto linear = [](std::uint8_t channel) {
        const double c = channel / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return (0.2126 * linear(color.r)) + (0.7152 * linear(color.g)) + (0.0722 * linear(color.b));
}

double contrast(const domain::Color& a, const domain::Color& b)
{
    const double one = luminance(a) + 0.05;
    const double other = luminance(b) + 0.05;
    return std::max(one, other) / std::min(one, other);
}

domain::Color mixed(const domain::Color& from, const domain::Color& to, double share)
{
    const auto channel = [share](std::uint8_t a, std::uint8_t b) {
        return static_cast<std::uint8_t>(std::lround(a + ((b - a) * share)));
    };
    return {channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b), 255};
}

struct Accent
{
    domain::Color color;
    domain::Color on; // what is read over it
};

// Windows' accent color (the rice sets it) as it is; away from the bar's own color only when it would get
// lost on it.
Accent accentOf(const domain::BarConfig& bar, bool light, const std::optional<domain::Color>& behind)
{
    DWORD value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, LR"(Software\Microsoft\Windows\DWM)", L"AccentColor",
                     RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
    {
        value = 0xFFD47800; // Windows' default blue (ABGR)
    }
    const auto channel = [value](unsigned shift) {
        return static_cast<std::uint8_t>((value >> shift) & 0xFFU);
    };
    domain::Color color{channel(0), channel(8), channel(16), 255};
    const auto finish = finishOf(bar, light, 1.0);
    const domain::Color ground =
        finish ? groundOf(*finish, behind.value_or(finish->tint)) : tintOf(bar, light);
    constexpr double kApart = 2.2;
    const domain::Color away =
        luminance(ground) > 0.4 ? domain::Color{0, 0, 0, 255} : domain::Color{255, 255, 255, 255};
    for (int step = 0; step < 6 && contrast(color, ground) < kApart; ++step)
    {
        color = mixed(color, away, 0.15);
    }
    // A very dark shade of itself, or white.
    constexpr double kDarkTextFrom = 0.22;
    const domain::Color on = luminance(color) > kDarkTextFrom ? mixed(color, {0, 0, 0, 255}, 0.84)
                                                              : domain::Color{255, 255, 255, 255};
    return {color, on};
}

// What Win+D does, marked as ours: the Win key hook lets it by.
void showDesktop()
{
    constexpr ULONG_PTR kOurs = 0x524D5753; // "RMWS" (WinKeyHook.cpp)
    std::array<INPUT, 4> keys{};
    const std::array<WORD, 4> order = {VK_LWIN, 'D', 'D', VK_LWIN};
    for (std::size_t i = 0; i < keys.size(); ++i)
    {
        keys[i].type = INPUT_KEYBOARD;
        keys[i].ki.wVk = order[i];
        keys[i].ki.dwFlags = i >= 2 ? KEYEVENTF_KEYUP : 0U;
        keys[i].ki.dwExtraInfo = kOurs;
    }
    SendInput(static_cast<UINT>(keys.size()), keys.data(), sizeof(INPUT));
}

// What a bar shows when it comes is there at once; what comes to it later grows in (RmwMotion in base.slint).
void settle(const Instance& instance)
{
    slint::Timer::single_shot(std::chrono::milliseconds(400), [weak = std::weak_ptr<BuiltUi>(instance)] {
        if (const auto strong = weak.lock())
        {
            strong->settle();
        }
    });
}

} // namespace

struct BarApp::Access
{
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_CLOSE)
        {
            // The core asks us to leave (bar off, Mira exiting): the loop ends and ~BarApp gives
            // the strips, Windows' taskbar and the tray's icons back. (Not DefWindowProc: it would destroy
            // this window and nothing else.) The core asks again until we are gone: written down once.
            static bool asked = false;
            if (!asked)
            {
                asked = true;
                log::info("bar: asked to leave");
            }
            slint::quit_event_loop();
            return 0;
        }
        auto* self = reinterpret_cast<BarApp*>( // NOLINT(performance-no-int-to-ptr)
            GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self != nullptr)
        {
            const auto* area = reinterpret_cast<const wchar_t*>(lParam); // NOLINT(performance-no-int-to-ptr)
            const bool themeChanged =
                message == WM_SETTINGCHANGE && area != nullptr && lstrcmpiW(area, L"ImmersiveColorSet") == 0;
            if (message == WM_SETTINGCHANGE && wParam == SPI_SETDESKWALLPAPER)
            {
                Backdrop::instance().refresh();
            }
            if (message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA)
            {
                self->roomChanged();
            }
            if (themeChanged)
            {
                SetTimer(window, kRecolorTimer, kRecolorDelayMs, nullptr);
                return 0;
            }
            if (message == WM_TIMER && wParam == kRecolorTimer)
            {
                KillTimer(window, kRecolorTimer);
                self->recolor();
                return 0;
            }
            if (message == self->m_customizeMessage && self->m_customizeMessage != 0)
            {
                // From the settings window: "edit on the screen".
                const auto tab = static_cast<int>(std::min<WPARAM>(wParam, 5));
                slint::invoke_from_event_loop(
                    [self, tab] { self->customize(static_cast<Customizer::Tab>(tab)); });
                return 0;
            }
            if (message == WM_DISPLAYCHANGE ||
                (message == self->m_taskbarCreated && self->m_taskbarCreated != 0))
            {
                self->scheduleRebuild(message !=
                                      WM_DISPLAYCHANGE); // an Explorer that starts knows no app bar
                return 0;
            }
            if (message == self->m_shellHook && self->m_shellHook != 0)
            {
                if (wParam == HSHELL_FLASH)
                {
                    WindowTracker::instance().asksForAttention(reinterpret_cast<void*>(
                        lParam)); // NOLINT(performance-no-int-to-ptr): the hook's window
                }
                return 0;
            }
            if (message == WM_TIMER && wParam == kRebuildTimer)
            {
                KillTimer(window, kRebuildTimer);
                if (!self->rebuild(std::exchange(self->m_everything, false)))
                {
                    log::info("bar: no plan anymore; leaving");
                    slint::quit_event_loop();
                }
                return 0;
            }
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
};

BarApp::BarApp(Win32Platform& loop, std::filesystem::path planFile, std::wstring bridgePipe)
    : m_loop(&loop)
    , m_planFile(std::move(planFile))
{
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &Access::proc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = kEventsClass;
    RegisterClassExW(&windowClass);
    // Top-level (hidden): message-only windows miss WM_DISPLAYCHANGE and TaskbarCreated.
    HWND events = CreateWindowExW(WS_EX_TOOLWINDOW, kEventsClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    if (events != nullptr)
    {
        SetWindowLongPtrW(events, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        m_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        ChangeWindowMessageFilterEx(events, m_taskbarCreated, MSGFLT_ALLOW, nullptr);
        m_customizeMessage = RegisterWindowMessageW(L"RicingManagerWindows.Customize");
        ChangeWindowMessageFilterEx(events, m_customizeMessage, MSGFLT_ALLOW, nullptr);
        if (RegisterShellHookWindow(events) != FALSE)
        {
            m_shellHook = RegisterWindowMessageW(L"SHELLHOOK");
        }
    }
    m_events = events;
    WindowTracker::instance().setOnAttention([] { BarWindow::peek(); });
    m_watch = std::make_unique<ScreenWatch>([this](const ScreenWatch::State& state) { stepAside(state); },
                                            [this] {
                                                for (const auto& shown : m_bars)
                                                {
                                                    shown->window->lookAgain();
                                                }
                                                if (m_island)
                                                {
                                                    m_island->lookAgain();
                                                }
                                                if (m_desk)
                                                {
                                                    m_desk->settle();
                                                }
                                            });
    // <data>\bar\bars.json -> <data>\widgets.json
    Personal::instance().open(m_planFile.parent_path().parent_path() / L"widgets.json");
    StudyLink::instance().open(m_planFile.parent_path().parent_path());
    setItemEditor([this](const Instance& instance, std::size_t zone, std::size_t index, ItemEdit how) {
        const auto shown =
            std::ranges::find_if(m_bars, [&](const auto& bar) { return bar->instance == instance; });
        if (shown != m_bars.end())
        {
            // The bar shows it already: what comes back from the rice finds it as it is. (The same bar on
            // another monitor follows.)
            const std::size_t which = (*shown)->index;
            const auto tell = [&](domain::BarConfig& bar) {
                auto& items = zone == 0 ? bar.left : zone == 1 ? bar.center : bar.right;
                if (index < items.size())
                {
                    how(items[index]);
                }
            };
            if (which < m_plan.bars.size())
            {
                tell(m_plan.bars[which]);
            }
            for (const auto& bar : m_bars)
            {
                if (bar->index == which)
                {
                    tell(bar->config);
                    wearPins(*bar);
                }
            }
            editBar(which, [zone, index, how = std::move(how), config = (*shown)->config](
                               domain::BarConfig& bar, const std::vector<domain::PaletteEntry>&) {
                ownZones(bar, config);
                auto& items = zone == 0 ? bar.left : zone == 1 ? bar.center : bar.right;
                if (index < items.size())
                {
                    how(items[index]);
                }
            });
        }
    });
    // The workspaces widget (M13) finds its monitor through its bar's window.
    setBarWindowLookup([this](const BuiltUi* instance) -> void* {
        for (const auto& shown : m_bars)
        {
            if (shown->instance.get() == instance && shown->window != nullptr)
            {
                return shown->window->hwnd();
            }
        }
        return nullptr;
    });
    if (!bridgePipe.empty())
    {
        auto self = platform::currentExecutable();
        const auto host = self ? self->parent_path() / L"rmw-plugin-host.exe" : std::filesystem::path();
        m_bridge = std::make_unique<PluginBridge>(
            std::move(bridgePipe), host,
            [this](bar::bridge::Message message) { onPluginMessage(std::move(message)); },
            [this] {
                m_bridge->send(bar::bridge::Hello{});
                sendInstances();
            });
    }
}

BarApp::~BarApp()
{
    if (m_events != nullptr)
    {
        // What comes while the bars go (broadcasts of the space they give back) finds no half-gone app.
        SetWindowLongPtrW(static_cast<HWND>(m_events), GWLP_USERDATA, 0);
        DeregisterShellHookWindow(static_cast<HWND>(m_events));
    }
    m_watch.reset();
    WindowTracker::instance().setOnAttention({});
    try
    {
        m_bridge.reset(); // joins its threads
        watchTray(false);
        watchDevPlugins({});
        if (m_windowSubscription != 0)
        {
            WindowTracker::instance().unsubscribe(m_windowSubscription);
        }
    }
    catch (...) // NOLINT(bugprone-empty-catch): the native taskbar must still come back below
    {
    }
    if (m_planWatch != nullptr)
    {
        m_loop->unwatch(m_planWatch);
        FindCloseChangeNotification(m_planWatch);
    }
    if (m_glassSubscription != 0)
    {
        Backdrop::instance().unsubscribe(m_glassSubscription);
    }
    m_customizer.reset();
    m_island.reset();
    m_pet.reset();
    m_buddy.reset();
    m_notice.reset();
    m_desk.reset();
    m_lock.reset();
    clear(); // every app bar removed, every strip given back
    setBarWindowLookup({});
    forgetSpace();
    shutdownPanels();
    PopupMenu::instance().shutdown();
    Prompt::instance().shutdown();
    Backdrop::instance().shutdown();
    Personal::instance().shutdown();
    setItemEditor({});
    finishRiceEdits();
    Tooltip::instance().shutdown();
    TrayHost::instance().shutdown(); // apps keep their icons in Explorer's tray
    m_native.show();
    if (m_events != nullptr)
    {
        DestroyWindow(static_cast<HWND>(m_events));
    }
}

void BarApp::writeSpace()
{
    std::vector<bar::SpaceEntry> entries;
    for (const auto& shown : m_bars)
    {
        if (shown->window != nullptr)
        {
            if (const bar::SpaceEntry entry = shown->window->space(); entry.window != 0)
            {
                entries.push_back(entry);
            }
        }
    }
    if (entries.empty())
    {
        forgetSpace();
        return;
    }
    std::string text = bar::spaceToJson(entries);
    if (text == m_spaceText)
    {
        return;
    }
    const auto file = m_planFile.parent_path() / L"space.json";
    // Cached, not flushed: it is for a crash of this process, which leaves it in Windows' cache all the same.
    if (auto written =
            platform::writeFileAtomic(file, std::as_bytes(std::span(text)), platform::Durability::Cached);
        !written)
    {
        log::warn("bar: cannot keep what it holds of the screen: {}", written.error().toString());
        return;
    }
    m_spaceText = std::move(text);
}

void BarApp::forgetSpace() noexcept
{
    if (m_spaceText.empty())
    {
        return;
    }
    try
    {
        std::error_code ec;
        std::filesystem::remove(m_planFile.parent_path() / L"space.json", ec);
    }
    catch (...) // NOLINT(bugprone-empty-catch): never throws past here; the core removes it after us
    {
    }
    m_spaceText.clear();
}

bool BarApp::start()
{
    // The core rewrites the plan (atomically) when the rice changes: follow it. Watched before the
    // first read, so a plan written in between is seen.
    void* watch = FindFirstChangeNotificationW(m_planFile.parent_path().c_str(), FALSE,
                                               FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
    if (watch != INVALID_HANDLE_VALUE)
    {
        m_planWatch = watch;
        m_loop->watch(watch, [this, watch] {
            FindNextChangeNotification(watch);
            // Only the plan counts. The bar's own space.json is in the same folder, taken away and written
            // again by every rebuild: following it, the bar rebuilt itself every 1.6 s for ever, and a click
            // that fell in between was lost.
            if (planVersion() != m_planVersion)
            {
                if (m_events != nullptr)
                {
                    SetTimer(static_cast<HWND>(m_events), kRebuildTimer, kReloadDelayMs, nullptr);
                }
            }
        });
    }
    return rebuild(false);
}

std::optional<BarApp::PlanVersion> BarApp::planVersion() const
{
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(m_planFile.c_str(), GetFileExInfoStandard, &data) == FALSE)
    {
        return std::nullopt; // gone: the bar leaves
    }
    const auto join = [](DWORD high, DWORD low) { return (std::uint64_t{high} << 32) | low; };
    return PlanVersion{join(data.ftLastWriteTime.dwHighDateTime, data.ftLastWriteTime.dwLowDateTime),
                       join(data.nFileSizeHigh, data.nFileSizeLow)};
}

void BarApp::scheduleRebuild(bool everything)
{
    if (m_events != nullptr)
    {
        m_everything = m_everything || everything;
        SetTimer(static_cast<HWND>(m_events), kRebuildTimer, kRebuildDelayMs, nullptr);
    }
}

void BarApp::scheduleReload()
{
    if (m_events != nullptr)
    {
        m_everything = true; // the plan is the same, a plugin's files are not
        SetTimer(static_cast<HWND>(m_events), kRebuildTimer, kReloadDelayMs, nullptr);
    }
}

void BarApp::watchDevPlugins(const std::vector<bar::PlanPlugin>& plugins)
{
    std::vector<std::filesystem::path> wanted;
    for (const auto& plugin : plugins)
    {
        if (plugin.dev && wanted.size() < kMaxDevWatches)
        {
            wanted.push_back(plugin.folder);
        }
    }
    std::erase_if(m_devWatches, [&](const auto& watch) {
        if (std::ranges::find(wanted, watch.first) != wanted.end())
        {
            return false;
        }
        m_loop->unwatch(watch.second);
        FindCloseChangeNotification(watch.second);
        return true;
    });
    for (const auto& folder : wanted)
    {
        if (std::ranges::any_of(m_devWatches, [&](const auto& watch) { return watch.first == folder; }))
        {
            continue;
        }
        void* watch = FindFirstChangeNotificationW(
            folder.c_str(), TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_DIR_NAME);
        if (watch == INVALID_HANDLE_VALUE)
        {
            continue;
        }
        m_devWatches.emplace_back(folder, watch);
        m_loop->watch(watch, [this, watch] {
            FindNextChangeNotification(watch);
            scheduleReload();
        });
    }
}

// Tries each plugin widget alone in `config`'s bar. The ones Slint refuses are left out, with
// Slint's messages pointed at their own files; true when one was.
bool BarApp::leaveOutBrokenWidgets(const domain::BarConfig& config)
{
    std::vector<std::string> broken;
    for (const auto& widget : m_plugins.all())
    {
        std::vector<bar::WidgetKind> kinds(builtinKinds().begin(), builtinKinds().end());
        kinds.push_back(widget->kind);
        bar::GeneratedBar generated =
            bar::generateBarSource(config, kinds, PluginWidgets::sourcesWith(*widget, builtinSources()));
        generated.source = bar::onlyUsed(generated.source);
        slint::interpreter::ComponentCompiler compiler;
        if (compiler.build_from_source(generated.source, "bar.slint"))
        {
            continue;
        }
        const std::size_t before = PluginWidgets::lineBefore(generated.source, widget->id);
        const auto lines = static_cast<std::size_t>(std::ranges::count(widget->checked.source, '\n'));
        for (const auto& diagnostic : compiler.diagnostics())
        {
            if (diagnostic.level != slint::interpreter::DiagnosticLevel::Error)
            {
                continue;
            }
            const std::size_t line = diagnostic.line;
            if (before != 0 && line > before && line <= before + lines)
            {
                log::error("bar: plugin widget {}: {}:{}:{}: {}", widget->id, widget->manifest.ui,
                           line - before, diagnostic.column, std::string_view(diagnostic.message));
            }
            else
            {
                // In the bar around it: the component does not fit what plugin.toml declares.
                log::error("bar: plugin widget {}: does not fit plugin.toml: {}", widget->id,
                           std::string_view(diagnostic.message));
            }
        }
        log::error("bar: plugin widget {} left out: Slint refuses it", widget->id);
        broken.push_back(widget->id);
    }
    for (const auto& id : broken)
    {
        m_plugins.remove(id, "the drawing does not compile");
    }
    return !broken.empty();
}

std::unique_ptr<slint::platform::WindowAdapter> BarApp::createAdapter()
{
    if (menuWantsWindow())
    {
        return makeMenuWindow();
    }
    if (Desk::wantsWindow())
    {
        return Desk::makeWindow();
    }
    if (Island::wantsWindow())
    {
        return Island::makeWindow();
    }
    if (offscreenWantsWindow())
    {
        return makeOffscreenWindow();
    }
    if (!m_pending)
    {
        // Slint asked for a window we did not plan (it should not): a hidden, harmless one.
        log::warn("bar: unexpected window request");
        return std::make_unique<BarWindow>(domain::BarConfig{},
                                           MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY));
    }
    auto window =
        std::make_unique<BarWindow>(m_pending->config, m_pending->monitor, std::move(m_pending->space));
    m_created = window.get();
    return window;
}

void BarApp::openStart(bool fromKey)
{
    if (!m_start)
    {
        return;
    }
    // The bar the click came from (under the mouse); for the Win key, the main monitor's.
    POINT cursor{};
    GetCursorPos(&cursor);
    const Shown* chosen = nullptr;
    const auto hasStart = [](const domain::BarConfig& config) {
        return std::ranges::any_of(
            std::array{&config.left, &config.center, &config.right}, [](const auto* zone) {
                return std::ranges::any_of(*zone, [](const auto& item) { return item.id == "start"; });
            });
    };
    for (const auto& shown : m_bars)
    {
        RECT rect{};
        if (!fromKey && shown->window != nullptr &&
            GetWindowRect(static_cast<HWND>(shown->window->hwnd()), &rect) != FALSE &&
            PtInRect(&rect, cursor) != FALSE)
        {
            chosen = shown.get();
            break;
        }
    }
    if (chosen == nullptr)
    {
        auto* const primary = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
        for (const auto& shown : m_bars)
        {
            if (shown->window != nullptr && hasStart(shown->config) &&
                MonitorFromWindow(static_cast<HWND>(shown->window->hwnd()), MONITOR_DEFAULTTONEAREST) ==
                    primary)
            {
                chosen = shown.get();
                break;
            }
        }
    }
    if (chosen == nullptr && !m_bars.empty())
    {
        chosen = m_bars.front().get();
    }
    if (chosen == nullptr || chosen->window == nullptr)
    {
        return;
    }
    const auto hwnd = static_cast<HWND>(chosen->window->hwnd());
    RECT rect{};
    GetWindowRect(hwnd, &rect);
    auto* const monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(monitor, &info);
    UINT dpiX = 96;
    UINT dpiY = 96;
    GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    StartAnchor anchor;
    anchor.bar = {rect.left, rect.top, rect.right, rect.bottom};
    anchor.work = {info.rcWork.left, info.rcWork.top, info.rcWork.right, info.rcWork.bottom};
    anchor.scale = dpiX / 96.0;
    anchor.edge = chosen->config.position;
    anchor.centered =
        std::ranges::any_of(chosen->config.center, [](const auto& item) { return item.id == "start"; });
    m_start->toggle(anchor, hwnd, !fromKey);
}

void BarApp::drop(std::unique_ptr<Shown> shown)
{
    if (shown)
    {
        std::erase_if(m_pluginSlots, [&](const PluginSlot& slot) { return slot.bar == shown->number; });
        shown->providers.clear();
        shown->instance->hide();
    }
}

void BarApp::clear()
{
    PopupMenu::instance().hide();
    while (!m_bars.empty())
    {
        auto shown = std::move(m_bars.back());
        m_bars.pop_back();
        drop(std::move(shown));
    }
    m_pluginSlots.clear();
}

bool BarApp::useAppIcons(const std::vector<bar::PlanAppIcon>& icons)
{
    // Each file is checked here, like any input: one that is not a valid .ico is left out.
    std::map<std::wstring, std::wstring> files;
    for (const auto& icon : icons)
    {
        auto bytes = platform::readFileLimited(icon.file, limits::kIconMaxBytes);
        if (!bytes)
        {
            log::warn("bar: the icon of {}: {}", icon.program, bytes.error().toString());
            continue;
        }
        if (auto valid = domain::validateIconFile(*bytes); !valid)
        {
            log::warn("bar: the icon of {}: {}", icon.program, valid.error().toString());
            continue;
        }
        files[utf8To16Lossy(icon.program)] = icon.file.native();
    }
    if (files == m_appIconFiles)
    {
        return false;
    }
    m_appIconFiles = files;
    providers::setAppIconFiles(std::move(files));
    WindowTracker::instance().forgetIcons();
    log::info("bar: {} program icons from the rice", m_appIconFiles.size());
    return true;
}

std::vector<BarApp::Screen> BarApp::screens()
{
    std::vector<Screen> found;
    platform::Win32DisplayTopology topology;
    if (auto monitors = topology.monitors())
    {
        for (const auto& monitor : *monitors)
        {
            const POINT center{(monitor.left + monitor.right) / 2, (monitor.top + monitor.bottom) / 2};
            found.push_back({{monitor.identityKey, monitor.primary, monitor.left, monitor.top, monitor.right,
                              monitor.bottom},
                             MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST),
                             96});
        }
    }
    else
    {
        log::warn("bar: monitors: {}", monitors.error().toString());
    }
    if (found.empty())
    {
        // Without the display drivers' word (a Remote Desktop session, a PC that wakes up): the rectangles
        // alone. Better than no bar and no Windows' taskbar either.
        EnumDisplayMonitors(
            nullptr, nullptr,
            [](HMONITOR monitor, HDC, LPRECT, LPARAM list) -> BOOL {
                MONITORINFOEXW info{};
                info.cbSize = sizeof(info);
                if (GetMonitorInfoW(monitor, &info) != FALSE)
                {
                    // NOLINTNEXTLINE(performance-no-int-to-ptr): EnumDisplayMonitors hands our pointer back
                    reinterpret_cast<std::vector<Screen>*>(list)->push_back(
                        {{utf16To8Lossy(info.szDevice), (info.dwFlags & MONITORINFOF_PRIMARY) != 0,
                          info.rcMonitor.left, info.rcMonitor.top, info.rcMonitor.right,
                          info.rcMonitor.bottom},
                         monitor,
                         96});
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&found));
    }
    for (Screen& screen : found)
    {
        UINT dpiX = 96;
        UINT dpiY = 96;
        GetDpiForMonitor(static_cast<HMONITOR>(screen.handle), MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
        screen.dpi = dpiX;
    }
    return found;
}

void BarApp::wearColors(const Shown& shown, bool light) const
{
    const auto& instance = shown.instance;
    const auto behind = Backdrop::instance().colorBehind(shown.window->rect());
    instance->set_property("bar-background", Value(backgroundOf(shown.config, light, behind)));
    instance->set_property("bar-radius", Value(static_cast<double>(shown.config.radius)));
    instance->set_property("bar-foreground", Value(slint::Brush(foregroundOf(shown.config, light, behind))));
    const Accent accent = accentOf(shown.config, light, behind);
    instance->set_property("bar-accent", Value(slint::Brush(colorOf(accent.color, 1.0))));
    instance->set_property("bar-on", Value(slint::Brush(colorOf(accent.on, 1.0))));
}

void BarApp::dressPanels()
{
    if (m_bars.empty())
    {
        return;
    }
    const PanelLook look = lookOf(*m_bars.front()->instance);
    Tooltip::instance().setLook(look);
    if (m_start)
    {
        m_start->setLook(look);
    }
}

void BarApp::recolor()
{
    const bool light = systemLight();
    for (const auto& shown : m_bars)
    {
        wearColors(*shown, light);
        shown->window->glassChanged(); // its ground is of those colors, too
    }
    showPicturesAgain("tray:"); // the ones in one tone are in those colors
    dressPanels();
    showIsland();
    log::info("bar: Windows' colors changed");
}

void BarApp::stepAside(const ScreenWatch::State& state)
{
    for (const auto& shown : m_bars)
    {
        const bool top = shown->config.position == domain::BarPosition::Top;
        bool aside = state.switcher == Switcher::TaskView || (top && state.switcher == Switcher::AltTab);
        if (top && state.dragging)
        {
            // Where Windows 11 lets its snap layouts down. It leaves as the window comes near, and comes back
            // once it is well away.
            const bar::Rect& rect = shown->window->rect();
            const double scale = shown->window->scale();
            const HMONITOR under = MonitorFromPoint({state.x, state.y}, MONITOR_DEFAULTTONEAREST);
            const double room = m_dragNear ? 180.0 : 60.0;
            m_dragNear =
                under == shown->window->monitor() && state.y < rect.bottom + static_cast<int>(room * scale);
            aside = aside || m_dragNear;
        }
        else if (top)
        {
            m_dragNear = false;
        }
        shown->window->stepAside(aside);
    }
}

void BarApp::barMenu(const Shown& shown)
{
    const bool pt = portuguese();
    std::vector<PopupRow> rows = {
        {.id = "customize", .label = pt ? "Personalizar" : "Customize", .icon = "paint"},
        {.id = "widgets",
         .label = pt ? "Widgets na \u00E1rea de trabalho" : "Widgets on the desktop",
         .icon = "sparkles"},
        {.id = "looks", .label = pt ? "Trocar o visual" : "Change the look", .icon = "palette"},
        {},
        {.id = "desktop",
         .label = pt ? "Mostrar a \u00E1rea de trabalho" : "Show the desktop",
         .icon = "desktop"},
        {.id = "tasks", .label = pt ? "Gerenciador de Tarefas" : "Task Manager", .icon = "pulse"},
        {},
        {.id = "off", .label = pt ? "Usar a barra do Windows" : "Use Windows' taskbar", .icon = "panel"}};
    PopupMenu::instance().show(
        *shown.instance, shown.window->hwnd(), std::move(rows), [this, raw = &shown](std::string_view id) {
            if (id == "customize" || id == "widgets")
            {
                // The bar may have been made again while the menu was open.
                const bool there =
                    std::ranges::any_of(m_bars, [&](const auto& one) { return one.get() == raw; });
                customize(id == "widgets" ? Customizer::Tab::Desk : Customizer::Tab::Pieces,
                          there ? raw : nullptr);
            }
            else if (id == "looks")
            {
                if (auto self = platform::currentExecutable())
                {
                    platform::openInBackground((self->parent_path() / L"rmw-settings.exe").native(),
                                               "bar: menu", L"--page home");
                }
            }
            else if (id == "tasks")
            {
                platform::openInBackground(L"taskmgr.exe", "bar: menu");
            }
            else if (id == "off")
            {
                switchPart("bar", false);
            }
            else if (id == "desktop")
            {
                showDesktop();
            }
        });
}

std::unique_ptr<BarApp::Shown> BarApp::makeBar(const domain::BarConfig& config, const Drawing& drawing,
                                               void* monitor, std::unique_ptr<AppBarSpace> space,
                                               bool replaces)
{
    m_pending = Pending{config, monitor, std::move(space)};
    m_created = nullptr;
    const Instance instance = drawing.definition ? interpretedUi(drawing.definition->create())
                                                 : makeBarUi(config, drawing.generated.slots);
    m_pending.reset();
    BarWindow* const created = std::exchange(m_created, nullptr);
    if (created == nullptr)
    {
        log::error("bar: Slint asked for no window");
        return nullptr;
    }
    useBarFont(created->window());
    created->learnScale();
    if (replaces)
    {
        created->skipIntroduction();
    }
    const std::weak_ptr<BuiltUi> weak = instance;
    created->setContentLength([weak] {
        if (auto strong = weak.lock())
        {
            if (auto value = strong->get_property("content-length"))
            {
                return value->to_number().value_or(0.0);
            }
        }
        return 0.0;
    });
    created->setMatte([weak](bool white) {
        if (auto strong = weak.lock())
        {
            const auto matte =
                white ? slint::Color::from_rgb_uint8(255, 255, 255) : slint::Color::from_rgb_uint8(0, 0, 0);
            strong->set_property("bar-matte", Value(slint::Brush(matte)));
        }
    });
    created->setRaised([this] {
        if (m_island)
        {
            m_island->raise();
        }
    });
    created->setSpaceChanged([this] {
        writeSpace();
        roomChanged();
    });
    auto shown = std::make_unique<Shown>(Shown{instance, {}, created, config, {}, 0, 0, {}});
    shown->number = m_nextBar++;
    created->setOnContext([this, raw = shown.get()](std::int32_t, std::int32_t) { barMenu(*raw); });
    if (m_glassSubscription == 0)
    {
        m_glassSubscription = Backdrop::instance().subscribe([this] {
            for (const auto& one : m_bars)
            {
                wearColors(*one, systemLight()); // what is read on it may be another
                one->window->glassChanged();
            }
        });
    }
    created->setGlass([created](const bar::Rect& part, const domain::BarConfig& now) {
        const bool light = systemLight();
        const auto finish = finishOf(now, light, created->scale());
        if (!finish)
        {
            return std::vector<std::uint32_t>{};
        }
        const auto behind = Backdrop::instance().colorBehind(part);
        const slint::Color ink = foregroundOf(now, light, behind);
        return Backdrop::instance().groundPixels(part, readable(*finish, behind.value_or(finish->tint),
                                                                {ink.red(), ink.green(), ink.blue(), 255}));
    });
    wearColors(*shown, systemLight());
    return shown;
}

bool BarApp::rebuild(bool everything)
{
    m_planVersion = planVersion(); // before the read: one written in between is seen as another
    const auto leave = [this] {
        if (m_customizer)
        {
            m_customizer->close();
        }
        clear();
        writeSpace(); // the old bars gave theirs back
        m_native.show();
        return false;
    };
    auto bytes = platform::readFileLimited(m_planFile, limits::kManifestMaxBytes);
    if (!bytes)
    {
        log::warn("bar: no plan: {}", bytes.error().toString());
        return leave();
    }
    auto plan =
        bar::planFromJson(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    if (!plan)
    {
        log::error("bar: {}", plan.error().toString());
        return leave();
    }
    if (bar::isEmpty(*plan))
    {
        m_desk.reset();
        m_lock.reset();
        m_pet.reset();
        m_buddy.reset();
        m_notice.reset();
        m_island.reset();
        return leave();
    }
    if (olderThanEdits(plan->riceFolder, plan->riceStamp))
    {
        // It tells of the rice before the last change made here: a widget moved twice in a row went back to
        // its first place until the next plan came. The screen stays as it is, and that one is waited for.
        SetTimer(static_cast<HWND>(m_events), kRebuildTimer,
                 static_cast<UINT>(editsSettleIn().count()) + kReloadDelayMs, nullptr);
        present(bar::Plan(m_plan), everything);
        return true;
    }
    if (plan->barsOff || plan->isOff("bar"))
    {
        plan->bars.clear(); // switched off: the rest stays
    }
    present(std::move(*plan), everything);
    return true;
}

void BarApp::present(bar::Plan plan, bool everything)
{
    const std::vector<Screen> monitors = screens();
    if (monitors.empty())
    {
        // Nowhere to show anything: Windows' taskbar for when there is, and another look in a moment.
        clear();
        m_native.show();
        SetTimer(static_cast<HWND>(m_events), kRebuildTimer, kNoMonitorRetryMs, nullptr);
        return;
    }
    const bool iconsChanged = useAppIcons(plan.appIcons);
    setPortuguese(plan.start.language == "pt-BR");
    setOurPanels(plan.ourPanels);
    setStartButton(plan.start.button);
    StudyLink::instance().tell(plan.study);
    Backdrop::instance().refresh(); // a look's wallpaper is on before its plan is written

    // What the host knows the plugins' widgets by goes from each bar to the one that takes its place.
    std::vector<bar::PluginKey> known;
    for (const PluginSlot& slot : m_pluginSlots)
    {
        known.push_back({slot.key, slot.widget->id, slot.config, slot.bar});
    }
    bar::PluginKeys keys(std::move(known));

    // The plugins' widgets. Loaded again, what a bar shows of the old ones is no more: every bar is made
    // again. As when Explorer restarted, which knows none of the places the old ones hold.
    if (everything || plan.plugins != m_loadedPlugins)
    {
        clear();
        PluginPanel::instance().forget();
        m_plugins.load(plan.plugins);
        m_loadedPlugins = plan.plugins;
        watchDevPlugins(plan.plugins);
    }
    std::deque<std::vector<bar::WidgetKind>> kinds; // each one stays: what is generated points into it
    kinds.push_back(m_plugins.kinds());
    std::string pluginSources = m_plugins.sources(builtinSources());

    // Which bar goes on which monitor (several may share one; each picks its monitors on its own), and what
    // it is made from: with the same text, the one that is there is the one it should be.
    struct Wanted
    {
        const domain::BarConfig* config = nullptr;
        std::size_t index = 0; // in the plan
        const Screen* screen = nullptr;
        std::string made;
    };
    std::vector<domain::MonitorFacts> facts;
    for (const Screen& screen : monitors)
    {
        facts.push_back(screen.facts);
    }
    std::vector<Wanted> wanted;
    for (const auto& config : plan.bars)
    {
        bar::Plan alone;
        alone.bars.push_back(bar::withoutPins(config)); // (its docks are told of those: wearPins)
        const std::string text = bar::toJson(alone);
        const std::array<domain::MonitorSelector, 1> selector{config.monitor};
        const auto owners = domain::resolveMonitorRules(selector, facts);
        for (std::size_t i = 0; i < owners.size(); ++i)
        {
            if (owners[i] == 0)
            {
                const auto& at = monitors[i].facts;
                wanted.push_back({&config, static_cast<std::size_t>(&config - plan.bars.data()), &monitors[i],
                                  std::format("{}|{}|{},{},{},{}|{}|{}|{}", text, at.identityKey, at.left,
                                              at.top, at.right, at.bottom, monitors[i].dpi,
                                              plan.start.language, domain::toString(plan.start.button))});
            }
        }
    }
    std::vector<std::unique_ptr<Shown>> old = std::exchange(m_bars, {});
    std::vector<std::unique_ptr<Shown>> next(wanted.size());
    for (std::size_t i = 0; i < wanted.size(); ++i)
    {
        const auto same = std::ranges::find_if(
            old, [&](const auto& shown) { return shown && shown->made == wanted[i].made; });
        if (same != old.end())
        {
            next[i] = std::move(*same);
            keys.keep(next[i]->number);
            next[i]->index = wanted[i].index;
            next[i]->config = *wanted[i].config;
        }
    }
    // The new ones are made while the old ones still show, and take their places.
    std::map<const domain::BarConfig*, Drawing> drawings;
    for (std::size_t i = 0; i < wanted.size(); ++i)
    {
        const auto& config = *wanted[i].config;
        if (next[i] || drawings.contains(&config))
        {
            continue;
        }
        Drawing drawing{bar::generateBarSource(config, kinds.back(), {}), std::nullopt};
        const bool ours = std::ranges::none_of(drawing.generated.slots, [this](const bar::Slot& slot) {
            return m_plugins.find(slot.kind->id) != nullptr;
        });
        if (!ours)
        {
            // With a plugin's widget in it, it is put together here. Slint never gives back what it compiled:
            // the same bar again (another look and back) is the one there was.
            slint::interpreter::ComponentCompiler compiler;
            const auto compile = [&] {
                drawing.generated = bar::generateBarSource(config, kinds.back(), pluginSources);
                std::string& source = drawing.generated.source;
                source = bar::onlyUsed(source);
                const auto known = m_definitions.find(source);
                if (known != m_definitions.end())
                {
                    drawing.definition = known->second;
                    return;
                }
                drawing.definition = compiler.build_from_source(source, "bar.slint");
                if (drawing.definition)
                {
                    m_definitions.emplace(source, *drawing.definition);
                }
            };
            compile();
            // A plugin widget the checks let through but Slint refuses must not take the bar down:
            // the ones Slint refuses alone are left out, and the rest shows.
            if (!drawing.definition && leaveOutBrokenWidgets(config))
            {
                kinds.push_back(m_plugins.kinds());
                pluginSources = m_plugins.sources(builtinSources());
                compile();
            }
            if (!drawing.definition)
            {
                // Only together do they fail: the bar shows without any.
                for (const auto& diagnostic : compiler.diagnostics())
                {
                    log::error("bar: with plugin widgets {}:{}: {}", diagnostic.line, diagnostic.column,
                               std::string_view(diagnostic.message));
                }
                log::error("bar: the plugin widgets do not compile; showing the bar without them");
                drawing.generated = bar::generateBarSource(config, builtinKinds(), {});
            }
        }
        for (const auto& unknown : drawing.generated.unknown)
        {
            log::warn("bar: no widget '{}'; left out", unknown);
        }
        drawings.emplace(&config, std::move(drawing));
    }
    // Which old bar each new one takes the place of: the same edge of the same monitor, holding the same kind
    // of space. The others go first: their strips are given back before new ones ask for theirs.
    std::vector<std::size_t> replaces(wanted.size(), old.size());
    for (std::size_t i = 0; i < wanted.size(); ++i)
    {
        if (next[i])
        {
            continue;
        }
        const auto& config = *wanted[i].config;
        for (std::size_t j = 0; j < old.size(); ++j)
        {
            if (old[j] && std::ranges::find(replaces, j) == replaces.end() &&
                old[j]->window->monitor() == wanted[i].screen->handle &&
                old[j]->config.position == config.position && old[j]->config.mode == config.mode &&
                old[j]->config.autohide == config.autohide)
            {
                replaces[i] = j;
                break;
            }
        }
    }
    for (std::size_t j = 0; j < old.size(); ++j)
    {
        if (old[j] && std::ranges::find(replaces, j) == replaces.end())
        {
            drop(std::move(old[j]));
        }
    }
    std::size_t made = 0;
    for (std::size_t i = 0; i < wanted.size(); ++i)
    {
        if (next[i])
        {
            m_bars.push_back(std::move(next[i]));
            continue;
        }
        const auto& config = *wanted[i].config;
        const Drawing& drawing = drawings.at(&config);
        std::unique_ptr<Shown> before = replaces[i] < old.size() ? std::move(old[replaces[i]]) : nullptr;
        const std::size_t replaced = before ? before->number : m_nextBar; // (the next one: no bar's yet)
        if (before)
        {
            before->providers.clear(); // what it shows stands still until the new one covers it
        }
        auto shown = makeBar(config, drawing, wanted[i].screen->handle,
                             before ? before->window->handOverSpace() : nullptr, before != nullptr);
        if (!shown)
        {
            drop(std::move(before));
            continue;
        }
        shown->made = wanted[i].made;
        shown->index = wanted[i].index;
        Shown& fresh = *shown;
        m_bars.push_back(std::move(shown)); // before its widgets: they look their bar up
        ++made;
        for (const auto& slot : drawing.generated.slots)
        {
            auto& prefixes = fresh.slots[slot.zone];
            prefixes.resize(std::max(prefixes.size(), slot.index + 1));
            prefixes[slot.index] = slot.prefix;
            if (const PluginWidget* widget = m_plugins.find(slot.kind->id))
            {
                PluginSlot plugin{keys.take(widget->id, slot.item->config, replaced,
                                            std::format("{}/{}", fresh.number, slot.prefix)),
                                  widget,
                                  slot.prefix,
                                  fresh.instance,
                                  slot.item->config,
                                  fresh.number,
                                  {}};
                for (const auto& callback : widget->manifest.callbacks)
                {
                    fresh.instance->set_callback(
                        std::format("{}-{}", slot.prefix, callback.name),
                        [this, key = plugin.key, name = callback.name](std::span<const Value> args) {
                            if (m_bridge)
                            {
                                m_bridge->send(bar::bridge::Event{key, name, valuesOf(args)});
                            }
                            BarWindow::contextTaken(); // a right click it answers is not the bar's
                            return Value();
                        });
                }
                if (const auto cached = m_pluginValues.find(plugin.key);
                    cached != m_pluginValues.end() && cached->second.plugin == widget->id)
                {
                    applyProperties(plugin, cached->second.values);
                }
                m_pluginSlots.push_back(std::move(plugin));
                continue;
            }
            if (auto provider = makeProvider(slot, fresh.instance))
            {
                fresh.providers.push_back(std::move(provider));
            }
        }
        fresh.instance->show();
        wearColors(fresh, systemLight()); // now that it has its place, and what is behind it is known
        fresh.window->drawNow();
        settle(fresh.instance);
        drop(std::move(before)); // under the new one, which has drawn itself where it was
    }
    std::vector<void*> hideOn;
    for (const auto& shown : m_bars)
    {
        if (shown->config.hideNativeTaskbar)
        {
            hideOn.push_back(shown->window->monitor());
        }
    }
    m_native.hide(std::move(hideOn));

    // Mira's Start (M11): made when the plan asks for it (again when it changes), in the
    // first bar's colors; the Win key opens it too when the user wants that.
    if (plan.start.ours && !m_bars.empty())
    {
        if (!m_start || plan.start != m_startPlan || iconsChanged)
        {
            m_start.reset();
            m_start = StartMenu::create(plan.start,
                                        [this](const std::vector<std::string>& pinned) { pinApps(pinned); });
        }
    }
    else
    {
        m_start.reset();
    }
    m_startPlan = plan.start;
    folders::choose(plan.ownFiles, m_planFile.parent_path().parent_path());
    setStartOpener(m_start ? std::function<bool()>([this] {
        openStart(false);
        return true;
    })
                           : std::function<bool()>());
    if (m_start && plan.start.winKey)
    {
        if (!m_winKey)
        {
            m_winKey = std::make_unique<WinKeyHook>(
                [this] { slint::invoke_from_event_loop([this] { openStart(true); }); },
                [] { folders::open({}, "bar: Win+E"); });
        }
    }
    else
    {
        m_winKey.reset();
    }
    // Values of widgets that are gone (or whose place another plugin took) go with them.
    std::erase_if(m_pluginValues, [this](const auto& entry) {
        return std::ranges::none_of(m_pluginSlots, [&](const PluginSlot& slot) {
            return slot.key == entry.first && slot.widget->id == entry.second.plugin;
        });
    });
    if (!m_pluginSlots.empty() && m_windowSubscription == 0)
    {
        // Window icons a plugin shows load late: show them when they come.
        m_windowSubscription =
            WindowTracker::instance().subscribe([this] { showPicturesAgain("window:"); });
    }
    sendInstances();
    writePluginProblems();
    m_plan = std::move(plan);
    for (const auto& shown : m_bars)
    {
        wearPins(*shown);
    }
    logMemory("the bars");
    showDesk(monitors, everything);
    logMemory("the widgets");
    showLock(monitors);
    writeSpace(); // every new bar in (each told of its own as it was placed, before it was listed)
    dressPanels();
    // Ready before the first right click.
    slint::Timer::single_shot(std::chrono::seconds(4), [] { PopupMenu::instance().warmUp(); });
    // By then the look before is gone, and the pictures of this one are made.
    slint::Timer::single_shot(std::chrono::seconds(9), [] {
        giveBackMemory();
        logMemory("all of it");
    });
    showPet();
    showBuddy();
    showNotice();
    showIsland();
    logMemory("the island and the animals");
    m_settled = true;
    roomChanged();
    if (m_customizer)
    {
        m_customizer->barChanged();
    }
    log::info("bar: {} bar window(s) shown, {} of them new", m_bars.size(), made);
}

void BarApp::makeDesk()
{
    m_desk = std::make_unique<Desk>(Desk::Host{
        .edit =
            [this](std::vector<domain::DeskWidget> shown,
                   std::function<void(std::vector<domain::DeskWidget>&)> how) {
                const bool theirs = comesFromRice(m_plan.sources.widgets);
                // Switched off, the screen shows none of the ones there are: they stay, and the new one turns
                // them on.
                const bool off = m_plan.isOff("widgets");
                if (off)
                {
                    how(m_plan.widgets);
                    switchPart("widgets", true);
                }
                else
                {
                    m_plan.widgets = shown;
                    how(m_plan.widgets); // the plan that says so comes later
                }
                editRice(m_plan.riceFolder, [shown = std::move(shown), how = std::move(how), theirs,
                                             off](domain::Rice& rice) {
                    if (!off && (!theirs || rice.widgets.size() != shown.size()))
                    {
                        rice.widgets = shown; // they came with another rice: this one takes them over
                    }
                    how(rice.widgets);
                    sayNone(rice, "widgets", rice.widgets.empty() && !theirs);
                });
                m_plan.sources.widgets = utf16To8Lossy(m_plan.riceFolder.native());
            },
        .addMore = [this] { customize(Customizer::Tab::Desk); },
    });
}

void BarApp::showLock(const std::vector<Screen>& monitors)
{
    if (!m_plan.lock)
    {
        m_lock.reset();
        return;
    }
    const auto first =
        std::ranges::find_if(monitors, [](const Screen& screen) { return screen.facts.primary; });
    const Screen& screen = first != monitors.end() ? *first : monitors.front(); // present() has one at least
    if (!m_lock)
    {
        m_lock = std::make_unique<LockWidgets>(m_planFile.parent_path().parent_path());
    }
    m_lock->show(*m_plan.lock,
                 {{screen.facts.right - screen.facts.left, screen.facts.bottom - screen.facts.top,
                   screen.dpi / 96.0, platform::isWindows11()},
                  screen.handle},
                 m_plan.start.language);
}

void BarApp::showDesk(const std::vector<Screen>& monitors, bool again)
{
    const bool off = m_plan.isOff("widgets");
    if (!m_desk)
    {
        if (m_plan.widgets.empty() || off)
        {
            return;
        }
        makeDesk();
    }
    std::vector<DeskScreen> screens;
    for (const Screen& screen : monitors)
    {
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        GetMonitorInfoW(static_cast<HMONITOR>(screen.handle), &info);
        screens.push_back({screen.facts,
                           {info.rcWork.left, info.rcWork.top, info.rcWork.right, info.rcWork.bottom},
                           screen.dpi / 96.0});
    }
    if (off)
    {
        bar::Plan without = m_plan;
        without.widgets.clear();
        m_desk->show(without, std::move(screens), again);
        return;
    }
    m_desk->show(m_plan, std::move(screens), again);
}

bool BarApp::comesFromRice(const std::string& source) const
{
    return source == utf16To8Lossy(m_plan.riceFolder.native());
}

void BarApp::editBar(std::size_t index,
                     std::function<void(domain::BarConfig&, const std::vector<domain::PaletteEntry>&)> how)
{
    const bool theirs = comesFromRice(m_plan.sources.bars);
    editRice(m_plan.riceFolder, [shown = m_plan.bars, index, theirs, palette = m_plan.palette,
                                 how = std::move(how)](domain::Rice& rice) {
        if (!theirs || rice.bars.size() != shown.size())
        {
            rice.bars = shown; // they came with another rice: this one takes them over
        }
        if (index < rice.bars.size())
        {
            how(rice.bars[index], palette);
        }
    });
}

// ---- changed on the screen
// -------------------------------------------------------------------------------------

std::optional<Customizer::Target> BarApp::customized() const
{
    const Shown* found = nullptr;
    for (const auto& shown : m_bars)
    {
        const bool there = shown->window->monitor() == m_customMonitor;
        if (shown->index == m_customIndex && (found == nullptr || there))
        {
            found = shown.get();
        }
    }
    if (found == nullptr)
    {
        return std::nullopt;
    }
    return Customizer::Target{found->instance, found->window, found->config, found->slots};
}

void BarApp::customize(Customizer::Tab tab, const Shown* bar)
{
    if (bar == nullptr && !m_bars.empty())
    {
        bar = m_bars.front().get();
    }
    if (bar != nullptr && (!m_customizer || !m_customizer->isOpen()))
    {
        m_customIndex = bar->index;
        m_customMonitor = bar->window->monitor();
    }
    if (!m_customizer)
    {
        // The bar on the screen as `config` says, now; the file follows.
        const auto show = [this](const domain::BarConfig& config) {
            if (m_customIndex < m_plan.bars.size())
            {
                bar::Plan plan = m_plan;
                plan.bars[m_customIndex] = config;
                present(std::move(plan), false);
            }
        };
        const auto keep = [this](const domain::BarConfig& config, std::vector<std::string> keys) {
            if (m_customIndex < m_plan.bars.size())
            {
                editBar(m_customIndex,
                        [before = m_plan.bars[m_customIndex], config, keys = std::move(keys)](
                            domain::BarConfig& raw, const std::vector<domain::PaletteEntry>& palette) {
                            bar::writeChange(raw, before, config, keys, palette);
                        });
            }
        };
        const auto wearStyle = [this, show](domain::BarStyle style) {
            if (m_customIndex < m_plan.bars.size())
            {
                const domain::BarConfig before = m_plan.bars[m_customIndex];
                editBar(m_customIndex, [before, style](domain::BarConfig& raw,
                                                       const std::vector<domain::PaletteEntry>& palette) {
                    bar::writeStyle(raw, before, style, palette);
                });
                show(bar::inStyle(before, style));
            }
        };
        const auto addToDesk = [this](std::string_view kind) {
            if (!m_desk)
            {
                makeDesk();
                showDesk(screens(), false);
            }
            m_desk->add(kind);
        };
        m_customizer = std::make_unique<Customizer>(Customizer::Host{
            .target = [this] { return customized(); },
            .plan = [this]() -> const bar::Plan& { return m_plan; },
            .look = [this] { return anyLook(); },
            .show = show,
            .keep = keep,
            .wearStyle = wearStyle,
            .addToDesk = addToDesk,
            .pet = [this](std::optional<domain::PetConfig> pet) { changePet(std::move(pet)); },
            .island =
                [this](bool on) { changeIsland(on ? std::optional(domain::IslandConfig{}) : std::nullopt); },
            .closed = {},
        });
    }
    m_customizer->open(tab);
    if (m_island)
    {
        showIsland();
    }
}

PanelLook BarApp::anyLook() const
{
    if (!m_bars.empty())
    {
        return lookOf(*m_bars.front()->instance);
    }
    // No bar: as Windows is, with its accent (the rice's, when it has one).
    const bool light = systemLight();
    PanelLook look;
    look.tint = light ? slint::Color::from_rgb_uint8(0xf6, 0xf5, 0xfa)
                      : slint::Color::from_rgb_uint8(0x1c, 0x1b, 0x24);
    look.foreground = light ? slint::Color::from_rgb_uint8(0x1b, 0x1b, 0x1f)
                            : slint::Color::from_rgb_uint8(0xf3, 0xf2, 0xf8);
    look.accent = colorOf(accentOf({}, light, std::nullopt).color, 1.0);
    return look;
}

PetGround BarApp::petGround() const
{
    const HMONITOR primary = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
    // On the bar at the bottom of the screen, when it is wide enough to walk on.
    const Shown* under = nullptr;
    for (const auto& shown : m_bars)
    {
        if (shown->config.position == domain::BarPosition::Bottom &&
            shown->window->rect().width() > 160 * shown->window->scale() &&
            (under == nullptr || shown->window->monitor() == primary))
        {
            under = shown.get();
        }
    }
    PetGround ground;
    ground.monitor = under != nullptr ? under->window->monitor() : primary;
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(static_cast<HMONITOR>(ground.monitor), &info) == FALSE)
    {
        return ground;
    }
    ground.ledge = {static_cast<double>(info.rcMonitor.left), static_cast<double>(info.rcMonitor.right),
                    static_cast<double>(info.rcWork.bottom)};
    if (under != nullptr)
    {
        ground.scale = under->window->scale();
        const bar::Rect now = under->window->rectNow();
        if (!now.empty())
        {
            const double corner = under->config.radius * ground.scale;
            ground.ledge = {now.left + corner, now.right - corner,
                            static_cast<double>(std::min<LONG>(now.top, info.rcMonitor.bottom))};
        }
        return ground;
    }
    UINT dpiX = 96;
    UINT dpiY = 96;
    GetDpiForMonitor(static_cast<HMONITOR>(ground.monitor), MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
    ground.scale = dpiX / 96.0;
    return ground;
}

void BarApp::pinApps(const std::vector<std::string>& pinned)
{
    m_plan.start.pinned = pinned;
    m_startPlan.pinned =
        pinned; // the menu shows them already: it is not made again for the plan that says so
    // With the bar, which may be of the rice before this one.
    const auto folder = utf8To16(m_plan.sources.bars);
    editRice(folder && !folder->empty() ? std::filesystem::path(*folder) : m_plan.riceFolder,
             [pinned](domain::Rice& rice) {
                 if (!rice.start)
                 {
                     rice.start.emplace();
                 }
                 rice.start->pinned = pinned;
             });
}

void BarApp::switchPart(std::string_view part, bool on)
{
    // The core keeps which parts are off, for every rice: asked through the command line, which waits for it.
    if (on)
    {
        std::erase(m_plan.off, part);
    }
    if (!askCore(m_planFile.parent_path().parent_path(),
                 std::format(L"part {} {}", utf8To16Lossy(part), on ? L"on" : L"off")))
    {
        log::warn("bar: cannot switch the {} {}", part, on ? "on" : "off");
        return;
    }
    log::info("bar: the {} switched {}", part, on ? "on" : "off");
}

void BarApp::wearPins(const Shown& shown) const
{
    const std::array<const std::vector<domain::BarItem>*, 3> zones = {
        &shown.config.left, &shown.config.center, &shown.config.right};
    for (std::size_t zone = 0; zone < zones.size(); ++zone)
    {
        const auto& items = *zones[zone];
        for (std::size_t i = 0; i < items.size() && i < shown.slots[zone].size(); ++i)
        {
            if (items[i].id == "dock")
            {
                dockWears(shown.instance, shown.slots[zone][i], bar::pinsOf(items[i]));
            }
        }
    }
}

void BarApp::showNotice()
{
    if (!m_notice)
    {
        if (!m_plan.update)
        {
            return;
        }
        const auto data = m_planFile.parent_path().parent_path();
        m_notice = std::make_unique<Notice>(
            Notice::Events{.look = [this] { return anyLook(); },
                           .install = [data] { static_cast<void>(askCore(data, L"update install")); },
                           .later = [data] { static_cast<void>(askCore(data, L"update later")); }});
    }
    m_notice->tell(m_plan.update);
}

void BarApp::showBuddy()
{
    if (!m_plan.buddy)
    {
        m_buddy.reset();
        return;
    }
    const auto accent = std::ranges::find(m_plan.palette, "accent", &domain::PaletteEntry::name);
    const domain::Color scarf =
        accent != m_plan.palette.end() ? accent->color : domain::Color{0xE8, 0x5D, 0x75, 255};
    if (m_buddy)
    {
        m_buddy->wear(*m_plan.buddy, scarf);
        return;
    }
    m_buddy = std::make_unique<BuddyWindow>(*m_plan.buddy, scarf, m_settled, m_planFile.parent_path());
}

void BarApp::showPet()
{
    if (!m_plan.pet || m_plan.isOff("pet"))
    {
        m_pet.reset();
        return;
    }
    if (!m_pet)
    {
        m_pet =
            std::make_unique<PetWindow>(*m_plan.pet, PetWindow::Host{.ground = [this] { return petGround(); },
                                                                     .menu = [this] { petMenu(); }});
        MenuWindow::setOnChange([this, alive = std::weak_ptr<int>(m_alive)] {
            if (!alive.expired() && m_pet)
            {
                m_pet->look();
            }
        });
    }
    else if (m_petShown.kind != m_plan.pet->kind || m_petShown.coat != m_plan.pet->coat ||
             m_petShown.color != m_plan.pet->color || m_petShown.size != m_plan.pet->size)
    {
        m_pet->wear(*m_plan.pet);
    }
    m_petShown = *m_plan.pet;
}

void BarApp::changePet(std::optional<domain::PetConfig> pet)
{
    const bool theirs = comesFromRice(m_plan.sources.pet);
    editRice(m_plan.riceFolder, [pet, theirs](domain::Rice& rice) {
        rice.pet = pet;
        sayNone(rice, "pet", !pet && !theirs);
    });
    if (pet && m_plan.isOff("pet"))
    {
        switchPart("pet", true); // chosen: it is meant to be seen
    }
    m_plan.pet = std::move(pet);
    m_plan.sources.pet = utf16To8Lossy(m_plan.riceFolder.native());
    showPet();
}

void BarApp::changeIsland(std::optional<domain::IslandConfig> island)
{
    const bool theirs = comesFromRice(m_plan.sources.island);
    editRice(m_plan.riceFolder, [island, theirs](domain::Rice& rice) {
        rice.island = island;
        sayNone(rice, "island", !island && !theirs);
    });
    if (island && m_plan.isOff("island"))
    {
        switchPart("island", true);
    }
    m_plan.island = std::move(island);
    m_plan.sources.island = utf16To8Lossy(m_plan.riceFolder.native());
    // Not inside the island's own menu: it may be the one that goes.
    slint::invoke_from_event_loop([this, alive = std::weak_ptr<int>(m_alive)] {
        if (!alive.expired())
        {
            showIsland();
        }
    });
}

void BarApp::roomChanged()
{
    m_roomSoon.start(slint::TimerMode::SingleShot, std::chrono::milliseconds(120), [this] { settleRoom(); });
    m_roomLater.start(slint::TimerMode::SingleShot, std::chrono::milliseconds(1200),
                      [this] { settleRoom(); });
}

void BarApp::settleRoom()
{
    if (m_desk)
    {
        showDesk(screens(), false); // the widgets that are where they should be stay so
    }
    if (m_island)
    {
        if (const auto place = islandPlace(); place && *place != m_islandAt)
        {
            showIsland();
        }
    }
}

std::optional<Island::Place> BarApp::islandPlace() const
{
    if (!m_plan.island)
    {
        return std::nullopt;
    }
    // Its monitor: the main one, or the one the rice says.
    const std::vector<Screen> monitors = screens();
    std::vector<domain::MonitorFacts> facts;
    for (const Screen& screen : monitors)
    {
        facts.push_back(screen.facts);
    }
    const std::array<domain::MonitorSelector, 1> selector{m_plan.island->monitor};
    const auto owners = domain::resolveMonitorRules(selector, facts);
    const Screen* on = nullptr;
    for (std::size_t i = 0; i < monitors.size(); ++i)
    {
        if (i < owners.size() && owners[i] == 0 && (on == nullptr || monitors[i].facts.primary))
        {
            on = &monitors[i];
        }
    }
    if (on == nullptr)
    {
        return std::nullopt;
    }
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(static_cast<HMONITOR>(on->handle), &info);
    Island::Place place{on->handle, (info.rcMonitor.left + info.rcMonitor.right) / 2, info.rcWork.top,
                        on->dpi / 96.0};
    // (While its bar is edited it is out of the way: something may be dropped there.)
    const bool editing = m_customizer && m_customizer->isOpen();
    bool barAbove = false;         // one that hides comes out of that edge, too
    const Shown* around = nullptr; // one whose middle is empty: that is its place
    for (const auto& shown : m_bars)
    {
        if (shown->window->monitor() != on->handle || shown->config.position != domain::BarPosition::Top)
        {
            continue;
        }
        const bar::Rect at = shown->window->rect();
        constexpr double kHalf = 320.0; // of what it takes open, and a little more
        const auto half = static_cast<std::int32_t>(std::lround(kHalf * place.scale));
        if (!editing && !shown->config.autohide && domain::withStyle(shown->config).center.empty() &&
            at.left <= place.middle - half && at.right >= place.middle + half)
        {
            around = shown.get();
        }
        // Under a bar at the top, the ones that take no room of the screen too.
        barAbove = true;
        place.line = shown->config.autohide ? place.line : std::max(place.line, at.bottom);
    }
    const bool notch = m_plan.island->shape == domain::IslandShape::Notch;
    if (around != nullptr)
    {
        // As the camera of a laptop has the middle of its menu bar.
        const bar::Rect at = around->window->rect();
        place.line = at.top;
        place.bar = at.height() / place.scale;
        place.notch = notch && at.top <= info.rcMonitor.top;
        return place;
    }
    // Cut out of the edge only where there is one: under a bar it is a pill.
    place.notch = notch && !barAbove && place.line <= info.rcMonitor.top;
    return place;
}

void BarApp::showIsland()
{
    if (!m_plan.island || m_plan.isOff("island"))
    {
        m_island.reset();
        return;
    }
    const auto place = islandPlace();
    if (!place)
    {
        m_island.reset(); // its monitor is not there now
        return;
    }
    m_islandAt = *place;
    if (!m_island)
    {
        m_island = std::make_unique<Island>(Island::Host{
            .look = [this] { return anyLook(); },
            .show =
                [this](std::vector<std::string> shows) {
                    domain::IslandConfig island = m_plan.island.value_or(domain::IslandConfig{});
                    island.shows = std::move(shows);
                    changeIsland(std::move(island));
                },
            .remove = [this] { changeIsland(std::nullopt); },
            .customize = [this] { customize(Customizer::Tab::Friends); },
        });
    }
    m_island->show(*m_plan.island, *place);
}

void BarApp::petMenu()
{
    const bool pt = portuguese();
    std::vector<PopupRow> rows = {{.label = "Pet", .icon = "paw", .heading = true}};
    const domain::PetConfig now = m_plan.pet.value_or(domain::PetConfig{});
    // The same drawing of the cat, in another coat.
    const std::string cat = now.kind == "mini" ? "mini" : "cat";
    const auto animal = friendOf(now.kind);
    if (animal)
    {
        for (const std::string_view kind : domain::petKinds())
        {
            if (const auto other = friendOf(kind))
            {
                rows.push_back({.id = std::string(kind),
                                .label = friendName(*other, pt),
                                .icon = "paw",
                                .checked = other == animal});
            }
        }
        rows.emplace_back();
        const auto coats = bar::buddy::coatsOf(*animal);
        for (const auto& coat : coats)
        {
            rows.push_back({.id = std::format("{}:{}", now.kind, coat.id),
                            .label = std::string(pt ? coat.nome : coat.name),
                            .icon = "palette",
                            .checked = now.coat == coat.id || (now.coat.empty() && coat.id == coats.front().id)});
        }
        rows.emplace_back();
        rows.push_back({.id = "cat", .label = pt ? "Gatos da barra" : "Cats of the bar", .icon = "sparkles"});
    }
    else
    {
        for (const std::string_view coat : domain::petCoats())
        {
            rows.push_back(
                {.id = std::format("{}:{}", cat, coat),
                 .label = petName(coat, pt),
                 .icon = "paw",
                 .checked = now.kind == cat &&
                            (now.coat == coat || (now.coat.empty() && coat == domain::petCoats().front()))});
        }
        rows.push_back(
            {.id = "eyes", .label = pt ? "Olhinhos" : "Eyes", .icon = "eye", .checked = now.kind == "eyes"});
        rows.emplace_back();
        rows.push_back({.id = "brasa", .label = pt ? "Bichinhos" : "Creatures", .icon = "sparkles"});
    }
    if (now.kind != "eyes" && !animal)
    {
        rows.push_back({.id = std::format("{}:{}", now.kind == "mini" ? "cat" : "mini", now.coat),
                        .label = now.kind == "mini" ? (pt ? "Gato detalhado" : "Detailed cat")
                                                    : (pt ? "Gato simples" : "Simple cat"),
                        .icon = "sparkles"});
    }
    if (now.size != domain::DeskSize::Large)
    {
        rows.push_back({.id = "larger", .label = pt ? "Aumentar" : "Larger", .icon = "plus"});
    }
    if (now.size != domain::DeskSize::Small)
    {
        rows.push_back({.id = "smaller", .label = pt ? "Diminuir" : "Smaller", .icon = "minus"});
    }
    rows.push_back({.id = "modify", .label = pt ? "Modificar..." : "Modify...", .icon = "paint"});
    rows.push_back({.id = "nap", .label = pt ? "Tirar uma soneca" : "Take a nap", .icon = "moon"});
    rows.push_back({.id = "remove",
                    .label = pt ? "Tirar o pet da tela" : "Send it away",
                    .icon = "trash",
                    .danger = true});
    PanelLook look = anyLook();
    PanelAnchor anchor = anchorAtMouse(look.edge);
    if (m_pet)
    {
        anchor.bar = m_pet->standing(); // over its head: one sees who is changing
    }
    PopupMenu::instance().show(
        look, anchor, nullptr, std::move(rows),
        [this](std::string_view id) {
            if (id == "nap")
            {
                if (m_pet)
                {
                    m_pet->nap();
                }
                return;
            }
            if (id == "modify")
            {
                customize(Customizer::Tab::Friends);
                return;
            }
            if (id == "remove")
            {
                changePet(std::nullopt);
                return;
            }
            domain::PetConfig pet = m_plan.pet.value_or(domain::PetConfig{});
            if (id == "larger" || id == "smaller")
            {
                pet.size = pet.size != domain::DeskSize::Medium ? domain::DeskSize::Medium
                           : id == "larger"                     ? domain::DeskSize::Large
                                                                : domain::DeskSize::Small;
                changePet(std::move(pet));
                return;
            }
            const auto colon = id.find(':');
            pet.kind = std::string(id.substr(0, colon));
            pet.coat = colon == std::string_view::npos ? std::string() : std::string(id.substr(colon + 1));
            changePet(std::move(pet));
        },
        this);
}

void BarApp::sendInstances()
{
    if (!m_bridge)
    {
        return;
    }
    bar::bridge::Instances instances;
    for (const auto& slot : m_pluginSlots)
    {
        instances.list.push_back({slot.key, slot.widget->id, slot.config});
    }
    m_bridge->send(instances);
}

void BarApp::onPluginMessage(bar::bridge::Message message)
{
    if (const auto* set = std::get_if<bar::bridge::Set>(&message))
    {
        const auto slot = std::ranges::find(m_pluginSlots, set->key, &PluginSlot::key);
        if (slot == m_pluginSlots.end() || set->properties.table() == nullptr)
        {
            return; // a widget the bar no longer shows
        }
        auto& entry = m_pluginValues[slot->key];
        if (entry.plugin != slot->widget->id)
        {
            log::info("bar: first values for {} ({})", slot->key, slot->widget->id);
            entry = {slot->widget->id, {}};
        }
        auto& cached = entry.values;
        for (const auto& member : *set->properties.table())
        {
            const auto found = std::ranges::find(cached, member.key, &domain::ValueMember::key);
            if (found != cached.end())
            {
                found->value = member.value;
            }
            else
            {
                cached.push_back(member);
            }
        }
        applyProperties(*slot, *set->properties.table());
    }
    else if (const auto* panel = std::get_if<bar::bridge::Panel>(&message))
    {
        onPluginPanel(*panel);
    }
    else if (const auto* action = std::get_if<bar::bridge::Action>(&message))
    {
        if (action->name == "settings")
        {
            const auto* plugin = action->arguments.find("plugin");
            const auto* id = plugin != nullptr ? std::get_if<std::string>(&plugin->data) : nullptr;
            const auto self = platform::currentExecutable();
            if (id != nullptr && domain::isValidPackageId(*id) && self)
            {
                platform::openInBackground((self->parent_path() / L"rmw-settings.exe").native(), "bar: plugin",
                                           L"--page plugins:" + utf8To16Lossy(*id));
            }
        }
        else if (action->name == "tray.click")
        {
            trayAction(*action);
        }
        else
        {
            windowAction(*action);
        }
    }
    else if (const auto* watch = std::get_if<bar::bridge::Watch>(&message))
    {
        watchTray(std::ranges::find(watch->providers, "tray") != watch->providers.end());
    }
    else if (const auto* hello = std::get_if<bar::bridge::Hello>(&message))
    {
        if (hello->version != bar::bridge::kVersion)
        {
            log::error("bar: the plugin host speaks bridge version {} (we speak {})", hello->version,
                       bar::bridge::kVersion);
        }
    }
}

void BarApp::applyProperties(PluginSlot& slot, const domain::Value::Table& properties, bool again)
{
    if (const auto instance = slot.instance.lock())
    {
        m_plugins.apply(*instance, *slot.widget, slot.prefix, properties, slot.rows, again);
    }
}

void BarApp::showPicturesAgain(std::string_view scheme)
{
    for (PluginSlot& slot : m_pluginSlots)
    {
        const auto cached = m_pluginValues.find(slot.key);
        if (cached == m_pluginValues.end())
        {
            continue;
        }
        domain::Value::Table with;
        std::ranges::copy_if(cached->second.values, std::back_inserter(with),
                             [&](const domain::ValueMember& one) { return namesImage(one.value, scheme); });
        applyProperties(slot, with, true);
    }
}

void BarApp::onPluginPanel(const bar::bridge::Panel& panel)
{
    using What = bar::bridge::Panel::What;
    static const domain::Value::Table kNothing;
    const auto& values = panel.properties.table() != nullptr ? *panel.properties.table() : kNothing;
    if (panel.what == What::Set)
    {
        PluginPanel::instance().update(panel.key, values);
        return;
    }
    if (panel.what == What::Close)
    {
        PluginPanel::instance().close(panel.key);
        return;
    }
    const auto say = [this, alive = std::weak_ptr<int>(m_alive)](const bar::bridge::Message& message) {
        if (!alive.expired() && m_bridge)
        {
            m_bridge->send(message);
        }
    };
    const auto closed = [say](const std::string& key) { say(bar::bridge::Panel{key, What::Close, {}}); };
    const auto slot = std::ranges::find(m_pluginSlots, panel.key, &PluginSlot::key);
    const auto instance = slot != m_pluginSlots.end() ? slot->instance.lock() : nullptr;
    const auto shown = std::ranges::find_if(
        m_bars, [&](const auto& one) { return slot != m_pluginSlots.end() && one->number == slot->bar; });
    if (!instance || shown == m_bars.end() ||
        !PluginPanel::instance().open(
            panel.key, *slot->widget, m_plugins, *instance, (*shown)->window->hwnd(), values,
            {[say](const std::string& key, const std::string& callback, domain::Value::Array arguments) {
                 say(bar::bridge::Event{key, callback, std::move(arguments), true});
             },
             closed}))
    {
        closed(panel.key); // it is not open: the plugin hears so
    }
}

void BarApp::writePluginProblems() const
{
    const auto file = m_planFile.parent_path() / L"plugins.json";
    std::error_code ec;
    if (m_plugins.problems().empty())
    {
        std::filesystem::remove(file, ec);
        return;
    }
    json::Json list = json::Json::object();
    for (const auto& [plugin, why] : m_plugins.problems())
    {
        list[plugin] = why;
    }
    const std::string text = json::dump(list);
    if (auto written = platform::writeFileAtomic(file, std::as_bytes(std::span(text))); !written)
    {
        log::warn("bar: {}", written.error().toString());
    }
}

void BarApp::watchTray(bool wanted)
{
    if (wanted == (m_traySubscription != 0))
    {
        if (wanted)
        {
            provideTray(); // another host asks (the one before it ended): it knows nothing yet
        }
        return;
    }
    if (!wanted)
    {
        TrayHost::instance().unsubscribe(m_traySubscription);
        m_traySubscription = 0;
        return;
    }
    log::info("bar: plugins watch the tray");
    m_traySubscription = TrayHost::instance().subscribe([this] {
        provideTray();
        showPicturesAgain("tray:"); // an icon that changed keeps its name
    });
    provideTray();
}

// What plugins see of the tray (provider "tray", sensitive: tips may say what the user does).
void BarApp::provideTray()
{
    if (!m_bridge)
    {
        return;
    }
    domain::Value::Array list;
    for (const auto& view : TrayHost::instance().icons())
    {
        if (view.icon.hidden)
        {
            continue;
        }
        list.push_back(domain::Value{domain::Value::Table{
            {"id", domain::Value{static_cast<std::int64_t>(view.icon.number)}},
            {"tip", domain::Value{view.tip}},
            {"app", domain::Value{view.app}},
            {"promoted", domain::Value{view.promoted}},
        }});
    }
    m_bridge->send(bar::bridge::Provide{"tray", domain::Value{std::move(list)}});
}

// tray.click { id = <icon>, button = "left" | "right" | "double" | "middle" }: as if the user
// clicked it in our bar (the plugin's widget got the click).
void BarApp::trayAction(const bar::bridge::Action& action)
{
    const auto* id = action.arguments.find("id");
    const auto* number = id != nullptr ? std::get_if<std::int64_t>(&id->data) : nullptr;
    const auto* buttonValue = action.arguments.find("button");
    const auto* button = buttonValue != nullptr ? std::get_if<std::string>(&buttonValue->data) : nullptr;
    const std::string which = button != nullptr ? *button : "left";
    std::optional<bar::tray::Gesture> gesture;
    if (which == "left")
    {
        gesture = bar::tray::Gesture::LeftClick;
    }
    else if (which == "right")
    {
        gesture = bar::tray::Gesture::RightClick;
    }
    else if (which == "double")
    {
        gesture = bar::tray::Gesture::DoubleClick;
    }
    else if (which == "middle")
    {
        gesture = bar::tray::Gesture::MiddleClick;
    }
    if (number == nullptr || *number <= 0 || !gesture ||
        TrayHost::instance().find(static_cast<std::uint64_t>(*number)) == nullptr)
    {
        log::warn("bar: tray.click: no such icon or button");
        return;
    }
    POINT cursor{};
    GetCursorPos(&cursor);
    TrayHost::instance().gesture(static_cast<std::uint64_t>(*number), *gesture, cursor.x, cursor.y);
}

void BarApp::windowAction(const bar::bridge::Action& action)
{
    const auto* id = action.arguments.find("id");
    std::uint64_t handle = 0;
    if (id != nullptr)
    {
        if (const auto* number = std::get_if<std::int64_t>(&id->data); number != nullptr && *number > 0)
        {
            handle = static_cast<std::uint64_t>(*number);
        }
    }
    auto* window =
        reinterpret_cast<void*>(static_cast<std::uintptr_t>(handle)); // NOLINT(performance-no-int-to-ptr)
    // Only windows a taskbar would show: a plugin cannot reach anything else.
    if (window == nullptr || !providers::isTaskbarWindow(window))
    {
        log::warn("bar: {}: not a window of the taskbar", action.name);
        return;
    }
    if (action.name == "window.activate")
    {
        providers::activateWindow(window); // the foreground now, not what the plugin last heard
    }
    else if (action.name == "window.focus")
    {
        providers::focusWindow(window);
    }
    else if (action.name == "window.minimize")
    {
        providers::minimizeWindow(window);
    }
    else if (action.name == "window.close")
    {
        providers::closeWindow(window);
    }
}

} // namespace rmw::barapp
