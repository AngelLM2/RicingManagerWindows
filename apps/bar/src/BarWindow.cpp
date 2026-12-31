#include "BarWindow.hpp"

#include "AppBarSpace.hpp"
#include "MenuWindow.hpp"
#include "Panel.hpp"
#include "ScreenWatch.hpp"
#include "SlintPlatform.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/platform/NativeTaskbar.hpp"
#include "rmw/platform/WindowsVersion.hpp"

#include <windows.h>

#include <dwmapi.h>
#include <shellapi.h>

#include <shellscalingapi.h>
#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>
#include <utility>
#include <vector>

namespace rmw::barapp
{
namespace
{

constexpr const wchar_t* kClassName = L"RicingManagerWindows.Bar";
constexpr UINT_PTR kTuckTimer = 2;
constexpr UINT_PTR kStripTimer = 5;
constexpr UINT_PTR kRegisterTimer = 7;
constexpr double kGrowMs = 180.0; // an auto-length bar changing length
constexpr UINT kStripCheckMs = 1000;
constexpr double kSlideMs = 200.0; // the bar sliding in, out of sight and back (M10)
constexpr UINT kTuckDelayMs = 700;
constexpr UINT kPeekMs = 3500; // an app asked for attention
constexpr LONG kPeek = 2;      // physical pixels left at the edge of an auto-hidden bar
constexpr unsigned kRegisterTries = 5;

// UI thread only.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
std::vector<BarWindow*> g_bars;
bool g_contextTaken = false;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

// Undocumented, stable since Windows 10 and what lets a window that never takes focus keep its
// acrylic (TranslucentTB uses it on the taskbar): asks DWM to draw acrylic behind OUR window.
// Looked up at run time; when absent the tint alone is drawn.
struct AccentPolicy
{
    int state = 0;
    int flags = 0;
    DWORD gradient = 0; // AABBGGRR
    int animation = 0;
};
struct CompositionData
{
    int attribute = 0;
    void* data = nullptr;
    SIZE_T size = 0;
};
using SetCompositionFn = BOOL(WINAPI*)(HWND, CompositionData*);
constexpr int kAccentAcrylic = 4;
constexpr int kAccentPolicyAttribute = 19;

// Windows' "Animation effects" (Settings > Accessibility > Visual effects): off, nothing slides.
bool animationsWanted() noexcept
{
    BOOL enabled = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) == FALSE || enabled != FALSE;
}

// Fast at first, gentle at the end.
double easeOut(double t) noexcept
{
    const double rest = 1.0 - t;
    return 1.0 - (rest * rest * rest);
}

UINT shellEdge(domain::BarPosition position) noexcept
{
    switch (position)
    {
    case domain::BarPosition::Top:
        return ABE_TOP;
    case domain::BarPosition::Left:
        return ABE_LEFT;
    case domain::BarPosition::Right:
        return ABE_RIGHT;
    case domain::BarPosition::Bottom:
        break;
    }
    return ABE_BOTTOM;
}

double scaleOf(HMONITOR monitor) noexcept
{
    UINT dpiX = 96;
    UINT dpiY = 96;
    if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)))
    {
        return 1.0;
    }
    return dpiX / 96.0;
}

bar::Rect fromRect(const RECT& rect) noexcept
{
    return {rect.left, rect.top, rect.right, rect.bottom};
}

} // namespace

struct BarWindow::Access
{
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const auto* create =
                reinterpret_cast<const CREATESTRUCTW*>(lParam); // NOLINT(performance-no-int-to-ptr)
            auto* creating = static_cast<BarWindow*>(create->lpCreateParams);
            creating->m_window = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(creating));
        }
        auto* self = reinterpret_cast<BarWindow*>( // NOLINT(performance-no-int-to-ptr)
            GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self == nullptr)
        {
            return DefWindowProcW(hwnd, message, wParam, lParam);
        }
        try
        {
            return self->handle(message, wParam, lParam);
        }
        catch (const std::exception& e)
        {
            log::error("bar window message {}: {}", message, e.what());
            return 0;
        }
    }
};

BarWindow::BarWindow(domain::BarConfig config, void* monitor, std::unique_ptr<AppBarSpace> space)
    : m_config(std::move(config))
    , m_monitor(monitor)
    , m_space(space ? std::move(space) : std::make_unique<AppBarSpace>(monitor))
    , m_autohide(m_config.autohide)
{
    const auto kind = m_config.background.kind;
    m_layered = !blursBehind(m_config, platform::isWindows11());
    m_translucent = kind != domain::BarBackground::Kind::Solid || m_config.radius > 0 ||
                    m_config.background.opacity.value_or(1.0) < 1.0;

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &Access::proc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    RegisterClassExW(&windowClass); // fails harmlessly when it already exists

    // Off Alt+Tab and the taskbar, above other windows, and never stealing focus: clicking a
    // window button must activate that window, not the bar.
    const DWORD exStyle =
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE | (m_layered ? WS_EX_LAYERED : 0UL);
    CreateWindowExW(exStyle, kClassName, L"Ricing Manager bar", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                    GetModuleHandleW(nullptr), this);
    if (m_window == nullptr)
    {
        log::error("bar window: CreateWindowEx failed ({})", GetLastError());
        return;
    }
    if (!m_layered)
    {
        applyBackdrop();
    }
    m_space->setOnNotified([this](unsigned what, std::intptr_t parameter) { notified(what, parameter); });
    m_sawFullscreen = besideFullscreenNow(); // Windows says so only when it changes
    m_besideFullscreen = m_sawFullscreen;
    g_bars.push_back(this);
}

BarWindow::~BarWindow()
{
    std::erase(g_bars, this);
    if (auto* loop = Win32Platform::current())
    {
        loop->cancelFrame(this);
    }
    const auto hwnd = static_cast<HWND>(m_window);
    if (hwnd != nullptr)
    {
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0); // one half torn down takes no message
    }
    m_space.reset(); // gives the reserved space back, unless another bar took it over
    releaseTarget();
    if (hwnd != nullptr)
    {
        DestroyWindow(hwnd);
    }
}

bar::SpaceEntry BarWindow::space() const noexcept
{
    if (!m_space || !m_space->enrolled() || m_window == nullptr)
    {
        return {};
    }
    return {reinterpret_cast<std::uintptr_t>(m_space->window()), m_screen, m_space->granted(),
            m_space->claimed()};
}

std::unique_ptr<AppBarSpace> BarWindow::handOverSpace()
{
    if (m_space)
    {
        m_space->setOnNotified({});
    }
    return std::move(m_space);
}

void BarWindow::noteSpace()
{
    if (const bar::SpaceEntry now = space(); now != m_toldSpace)
    {
        m_toldSpace = now;
        if (m_spaceChanged)
        {
            m_spaceChanged();
        }
    }
}

slint::PhysicalSize BarWindow::size()
{
    // What Slint draws: the window's pixels, supersampled.
    return slint::PhysicalSize({static_cast<std::uint32_t>(m_rect.width()) * m_factor,
                                static_cast<std::uint32_t>(m_rect.height()) * m_factor});
}

void BarWindow::set_visible(bool visible)
{
    m_visible = visible;
    if (m_window == nullptr)
    {
        return;
    }
    if (visible)
    {
        if (m_rect.empty())
        {
            // The first time: a floating bar slides in from its edge (a reserving one is an app bar:
            // it stays in its strip, where the shell put it).
            if (!m_introduced && animationsWanted() && m_config.mode == domain::BarMode::Float)
            {
                m_reveal = 0.0;
            }
            m_introduced = true;
            place();
            if (m_reveal < 1.0)
            {
                slideTo(1.0);
            }
        }
        ShowWindow(static_cast<HWND>(m_window), SW_SHOWNOACTIVATE);
        request_redraw();
    }
    else
    {
        ShowWindow(static_cast<HWND>(m_window), SW_HIDE);
    }
}

void BarWindow::request_redraw()
{
    if (!m_painting && !m_redrawPending && m_window != nullptr)
    {
        m_redrawPending = true;
        wantFrame();
    }
}

void BarWindow::wantFrame()
{
    if (auto* loop = Win32Platform::current())
    {
        loop->nextFrame(this, [this] { frame(); });
    }
}

void BarWindow::frame()
{
    bool more = stepSlide();
    more = stepGrow() || more;
    if (m_redrawPending || window().has_active_animations())
    {
        render();
        more = more || window().has_active_animations();
    }
    if (more || m_growing || m_redrawPending)
    {
        wantFrame();
    }
}

void BarWindow::drawNow()
{
    slint::platform::update_timers_and_animations();
    render();
}

BarPicture BarWindow::pictureOf(const std::function<void(bool bare)>& bare)
{
    BarPicture picture;
    if (m_rect.empty() || !m_matte)
    {
        return picture;
    }
    slint::platform::update_timers_and_animations();
    Surface surface;
    surface.resize(static_cast<std::uint32_t>(m_rect.width()), static_cast<std::uint32_t>(m_rect.height()),
                   m_factor);
    m_painting = true;
    bare(true);
    surface.paint(
        [this](std::span<slint::Rgb8Pixel> buffer, std::size_t stride) {
            [[maybe_unused]] const auto region = m_renderer.render(buffer, stride);
        },
        true, [this](bool white) { m_matte(white); });
    bare(false);
    m_painting = false;
    picture.width = m_rect.width();
    picture.height = m_rect.height();
    picture.pixels.assign(surface.pixels().begin(), surface.pixels().end());
    request_redraw();
    return picture;
}

providers::IconPixels BarPicture::cut(int left, int top, int cutWidth, int cutHeight) const
{
    left = std::clamp(left, 0, width);
    top = std::clamp(top, 0, height);
    cutWidth = std::clamp(cutWidth, 0, width - left);
    cutHeight = std::clamp(cutHeight, 0, height - top);
    providers::IconPixels out;
    if (cutWidth == 0 || cutHeight == 0)
    {
        return out;
    }
    out.width = cutWidth;
    out.height = cutHeight;
    out.rgba.reserve(static_cast<std::size_t>(cutWidth) * static_cast<std::size_t>(cutHeight) * 4);
    for (int y = top; y < top + cutHeight; ++y)
    {
        for (int x = left; x < left + cutWidth; ++x)
        {
            const std::uint32_t p = pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                                           static_cast<std::size_t>(x)];
            const std::uint32_t a = p >> 24U;
            const auto straight = [a](std::uint32_t c) {
                return static_cast<std::uint8_t>(a == 0 ? 0 : std::min(255U, c * 255U / a));
            };
            out.rgba.insert(out.rgba.end(), {straight((p >> 16U) & 0xFFU), straight((p >> 8U) & 0xFFU),
                                             straight(p & 0xFFU), static_cast<std::uint8_t>(a)});
        }
    }
    return out;
}

bool BarWindow::isBar(void* hwnd) noexcept
{
    return hwnd != nullptr &&
           std::ranges::any_of(g_bars, [&](const BarWindow* bar) { return bar->m_window == hwnd; });
}

std::optional<domain::BarPosition> BarWindow::edgeOf(void* hwnd) noexcept
{
    const auto bar = std::ranges::find_if(g_bars, [&](const BarWindow* b) { return b->m_window == hwnd; });
    return hwnd != nullptr && bar != g_bars.end() ? std::optional((*bar)->m_config.position) : std::nullopt;
}

void BarWindow::peek()
{
    for (BarWindow* bar : g_bars)
    {
        if (bar->m_autohide && bar->m_tucked)
        {
            bar->untuck();
            SetTimer(static_cast<HWND>(bar->m_window), kTuckTimer, kPeekMs, nullptr);
        }
    }
}

void BarWindow::hold(void* hwnd, bool on)
{
    const auto bar = std::ranges::find_if(g_bars, [&](const BarWindow* b) { return b->m_window == hwnd; });
    if (hwnd == nullptr || bar == g_bars.end())
    {
        return;
    }
    (*bar)->m_holds = std::max(0, (*bar)->m_holds + (on ? 1 : -1));
    if (!on && (*bar)->m_autohide)
    {
        SetTimer(static_cast<HWND>(hwnd), kTuckTimer, kTuckDelayMs, nullptr);
    }
}

void BarWindow::contextTaken() noexcept
{
    g_contextTaken = true;
}

void BarWindow::lookAgain()
{
    if (m_sawFullscreen && !besideFullscreenNow())
    {
        m_sawFullscreen = false;
        m_besideFullscreen = false;
        SetWindowPos(static_cast<HWND>(m_window), HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

bool BarWindow::besideFullscreenNow() const
{
    return fullscreenOn(m_monitor);
}

void BarWindow::registerAppBar()
{
    if (m_space->enrolled())
    {
        return;
    }
    if (m_space->enroll())
    {
        m_registerTries = 0;
    }
    else if (m_registerTries < kRegisterTries)
    {
        // Explorer was busy (it is while Windows starts): without a place of its own the bar covers the
        // windows and never hears of a fullscreen app. Asked again in 1, 2, 4... seconds.
        SetTimer(static_cast<HWND>(m_window), kRegisterTimer, 1000U << m_registerTries, nullptr);
        log::warn("bar: Windows did not take it as an app bar (try {})", ++m_registerTries);
    }
}

void BarWindow::place()
{
    const auto hwnd = static_cast<HWND>(m_window);
    const auto monitor = static_cast<HMONITOR>(m_monitor);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (hwnd == nullptr || !m_space || GetMonitorInfoW(monitor, &info) == FALSE)
    {
        return; // the monitor is gone: the app rebuilds its bars
    }
    learnScale();

    // Every bar is an app bar, so it hears about fullscreen apps; only Reserve bars take space.
    registerAppBar();
    m_screen = fromRect(info.rcMonitor);
    // An auto-hidden bar takes no space and sits at the very edge, like Windows' own.
    bar::Rect area = m_autohide ? m_screen : fromRect(info.rcWork);
    if (m_config.mode == domain::BarMode::Reserve && m_space->enrolled() && !m_autohide)
    {
        area = m_space->take(shellEdge(m_config.position), bar::reservation(m_config, m_screen, m_scale));
        // Explorer works the work area out a moment later: looked at then (for the logs).
        SetTimer(hwnd, kStripTimer, kStripCheckMs, nullptr);
    }
    noteSpace();

    m_area = area;
    m_placedContent = m_config.length.fit && m_contentLength ? m_contentLength() : 0.0;
    m_shownContent = m_placedContent; // placed anew: no growing on the way
    m_growing = false;
    const bar::Rect rect = bar::windowRect(m_config, area, m_scale, m_placedContent);
    if (rect.empty())
    {
        return;
    }
    if (rect.width() != m_rect.width() || rect.height() != m_rect.height() || m_dc == nullptr ||
        m_surface.factor() != m_factor)
    {
        resizeTarget(rect.width(), rect.height());
    }
    m_rect = rect;
    const bar::Rect at = currentRect();
    SetWindowPos(hwnd, m_besideFullscreen ? HWND_BOTTOM : HWND_TOPMOST, at.left, at.top, rect.width(),
                 rect.height(), SWP_NOACTIVATE);
    if (m_autohide && !m_tucked)
    {
        SetTimer(hwnd, kTuckTimer, kTuckDelayMs * 2, nullptr); // seen once, then out of the way
    }
    window().dispatch_resize_event(slint::LogicalSize(
        {static_cast<float>(rect.width() / m_scale), static_cast<float>(rect.height() / m_scale)}));
    request_redraw();
}

void BarWindow::learnScale()
{
    m_scale = scaleOf(static_cast<HMONITOR>(m_monitor));
    m_factor = m_scale < 1.75 ? 2 : 1; // from 175% on, the pixels are small enough as they are
    window().dispatch_scale_factor_change_event(static_cast<float>(m_scale * m_factor));
}

void BarWindow::checkStrip()
{
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (m_config.mode != domain::BarMode::Reserve || !m_space || !m_space->enrolled() || m_autohide ||
        m_space->granted().empty() || GetMonitorInfoW(static_cast<HMONITOR>(m_monitor), &info) == FALSE)
    {
        return;
    }
    const bar::Rect work = fromRect(info.rcWork);
    const bar::Rect& reserved = m_space->granted();
    if (work.left < reserved.right && reserved.left < work.right && work.top < reserved.bottom &&
        reserved.top < work.bottom)
    {
        // Seen in the Sandbox and on the owner's PC (v1.6, at every apply): right after Windows'
        // taskbar went in or out of auto-hide, Explorer may leave a strip it granted in the work area.
        // Asking again, or the bar leaving and coming back, changed nothing; the work area set and
        // announced is put back by Explorer at once. Set without the announcement, it stays.
        log::warn("bar: Windows still counts the strip {},{} {}x{} in the work area ({},{} {}x{})",
                  reserved.left, reserved.top, reserved.width(), reserved.height(), work.left, work.top,
                  work.width(), work.height());
        claimWorkArea(work);
        return;
    }
    // The other way round: after Explorer restarts it may keep counting its own taskbar, which this bar
    // hides, and windows would stop short of the bar by that much.
    const LONG gap = [&]() -> LONG {
        switch (shellEdge(m_config.position))
        {
        case ABE_TOP:
            return work.top - reserved.bottom;
        case ABE_BOTTOM:
            return reserved.top - work.bottom;
        case ABE_LEFT:
            return work.left - reserved.right;
        default:
            return reserved.left - work.right;
        }
    }();
    if (gap > 0 && m_config.hideNativeTaskbar && gap == platform::hiddenTaskbarDepth(m_monitor))
    {
        log::warn("bar: Windows still counts its hidden taskbar ({} px) in the work area ({},{} {}x{})", gap,
                  work.left, work.top, work.width(), work.height());
        claimWorkArea(work);
    }
}

void BarWindow::claimWorkArea(const bar::Rect& work)
{
    constexpr int kMaxClaimsPerMinute = 6;
    const auto now = std::chrono::steady_clock::now();
    if (now - m_claimsSince > std::chrono::minutes(1))
    {
        m_claimsSince = now;
        m_claims = 0;
    }
    if (++m_claims > kMaxClaimsPerMinute)
    {
        if (m_claims == kMaxClaimsPerMinute + 1)
        {
            log::warn("bar: Explorer keeps taking the strip back; left to it for a minute");
        }
        return;
    }
    RECT area{work.left, work.top, work.right, work.bottom};
    switch (shellEdge(m_config.position))
    {
    case ABE_TOP:
        area.top = m_space->granted().bottom;
        break;
    case ABE_BOTTOM:
        area.bottom = m_space->granted().top;
        break;
    case ABE_LEFT:
        area.left = m_space->granted().right;
        break;
    default:
        area.right = m_space->granted().left;
        break;
    }
    if (area.right <= area.left || area.bottom <= area.top)
    {
        return;
    }
    if (SystemParametersInfoW(SPI_SETWORKAREA, 0, &area, 0) == FALSE)
    {
        log::warn("bar: cannot set the work area aside ({})", GetLastError());
        return;
    }
    m_space->claim();
    noteSpace();
    log::info("bar: the work area is now {},{} {}x{}, set by the bar", area.left, area.top,
              area.right - area.left, area.bottom - area.top);
    refitMaximized(work, fromRect(area));
}

void BarWindow::refitMaximized(const bar::Rect& before, const bar::Rect& after) const
{
    struct Context
    {
        HMONITOR monitor = nullptr;
        bar::Rect before;
        bar::Rect after;
        DWORD self = 0;
    };
    Context context{static_cast<HMONITOR>(m_monitor), before, after, GetCurrentProcessId()};
    // A maximized window keeps its borders past the work area's edges (DWM's invisible frame): each
    // edge moves by as much as the work area's did.
    EnumWindows(
        [](HWND window, LPARAM parameter) -> BOOL {
            // NOLINTNEXTLINE(performance-no-int-to-ptr): EnumWindows hands its context back as an LPARAM
            const auto& c = *reinterpret_cast<const Context*>(parameter);
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            RECT rect{};
            if (pid == c.self || IsWindowVisible(window) == FALSE || IsZoomed(window) == FALSE ||
                MonitorFromWindow(window, MONITOR_DEFAULTTONULL) != c.monitor ||
                GetWindowRect(window, &rect) == FALSE)
            {
                return TRUE;
            }
            rect.left += c.after.left - c.before.left;
            rect.top += c.after.top - c.before.top;
            rect.right += c.after.right - c.before.right;
            rect.bottom += c.after.bottom - c.before.bottom;
            SetWindowPos(window, nullptr, rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                         SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&context));
}

bar::Rect BarWindow::tuckedRect() const noexcept
{
    bar::Rect at = m_rect;
    const LONG peek = m_fades ? 0 : kPeek; // out of the way: all of it
    const auto shift = [&](std::int32_t dx, std::int32_t dy) {
        at.left += dx;
        at.right += dx;
        at.top += dy;
        at.bottom += dy;
    };
    switch (m_config.position)
    {
    case domain::BarPosition::Top:
        shift(0, m_screen.top - (m_rect.bottom - peek));
        break;
    case domain::BarPosition::Left:
        shift(m_screen.left - (m_rect.right - peek), 0);
        break;
    case domain::BarPosition::Right:
        shift(m_screen.right - peek - m_rect.left, 0);
        break;
    case domain::BarPosition::Bottom:
        shift(0, m_screen.bottom - peek - m_rect.top);
        break;
    }
    return at;
}

void BarWindow::settle()
{
    const double wanted = m_aside || m_tucked ? 0.0 : 1.0;
    request_redraw(); // tucked, its clear pixels catch the mouse; shown, they let it through
    if (!animationsWanted())
    {
        m_revealTarget = wanted;
        m_reveal = wanted;
        moveThere();
        return;
    }
    if (m_reveal != wanted)
    {
        slideTo(wanted);
    }
    else
    {
        m_revealTarget = wanted;
    }
}

void BarWindow::tuck()
{
    m_tucked = true;
    settle();
}

void BarWindow::untuck()
{
    m_tucked = false;
    settle();
}

void BarWindow::stepAside(bool aside)
{
    if (aside != m_aside && m_window != nullptr && !m_rect.empty())
    {
        m_aside = aside;
        m_fades = m_fades || aside; // it fades too: past the edge there may be another monitor
        settle();
    }
}

bar::Rect BarWindow::currentRect() const noexcept
{
    if (m_reveal >= 1.0)
    {
        return m_rect;
    }
    const bar::Rect hidden = tuckedRect();
    const double t = easeOut(std::clamp(m_reveal, 0.0, 1.0));
    const auto mix = [t](std::int32_t from, std::int32_t to) {
        return from + static_cast<std::int32_t>(std::lround((to - from) * t));
    };
    return {mix(hidden.left, m_rect.left), mix(hidden.top, m_rect.top), mix(hidden.right, m_rect.right),
            mix(hidden.bottom, m_rect.bottom)};
}

void BarWindow::moveThere()
{
    const bar::Rect at = currentRect();
    SetWindowPos(static_cast<HWND>(m_window), nullptr, at.left, at.top, 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (m_fades)
    {
        show(); // as solid as it is there
        m_fades = m_aside || m_reveal < 1.0;
    }
}

void BarWindow::slideTo(double reveal)
{
    m_revealTarget = reveal;
    m_slideLast = std::chrono::steady_clock::now();
    wantFrame();
}

bool BarWindow::stepSlide()
{
    if (m_reveal == m_revealTarget)
    {
        return false;
    }
    const auto now = std::chrono::steady_clock::now();
    // A frame that came late (the first ones, while the rest of the look is made) moves it no farther than a
    // few in time would: the bar jumped into place where nothing could be drawn for the length of the slide.
    const double passed =
        std::min(kSlideMs / 5.0, std::chrono::duration<double, std::milli>(now - m_slideLast).count());
    const double step = passed / kSlideMs;
    m_slideLast = now;
    m_reveal = m_revealTarget > m_reveal ? std::min(m_revealTarget, m_reveal + step)
                                         : std::max(m_revealTarget, m_reveal - step);
    moveThere();
    if (m_reveal == m_revealTarget)
    {
        request_redraw(); // there: what is clear catches the mouse, or not (present())
    }
    return m_reveal != m_revealTarget;
}

void BarWindow::growTo(double content)
{
    m_placedContent = content;
    // What it shows is moving by itself (an app's name unfolds): the bar goes with it, frame by frame. A
    // second movement on top of that one lagged behind it and cut the name.
    if (!animationsWanted() || m_rect.empty() || window().has_active_animations())
    {
        m_shownContent = content;
        m_growing = false;
        reshape();
        return;
    }
    // From where it is now (a change on the way starts again from there).
    m_growFrom = m_shownContent;
    m_growStart = std::chrono::steady_clock::now();
    m_growing = true;
    wantFrame();
}

void BarWindow::settleLength()
{
    if (m_config.length.fit && m_contentLength)
    {
        m_placedContent = m_contentLength();
        m_shownContent = m_placedContent;
        m_growing = false;
        reshape();
    }
}

bool BarWindow::stepGrow()
{
    if (!m_growing)
    {
        return false;
    }
    const double t =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - m_growStart).count() /
        kGrowMs;
    m_growing = t < 1.0;
    m_shownContent = m_growing ? m_growFrom + ((m_placedContent - m_growFrom) * easeOut(t)) : m_placedContent;
    reshape();
    return m_growing;
}

void BarWindow::reshape()
{
    const bar::Rect rect = bar::windowRect(m_config, m_area, m_scale, m_shownContent);
    if (rect.empty() || rect == m_rect)
    {
        return;
    }
    if (rect.width() != m_rect.width() || rect.height() != m_rect.height())
    {
        resizeTarget(rect.width(), rect.height());
    }
    m_rect = rect;
    if (!m_layered)
    {
        // A layered window takes its new place and size with its next frame (UpdateLayeredWindow, in
        // present()): moving it now would show the old frame stretched for an instant.
        const bar::Rect at = currentRect();
        SetWindowPos(static_cast<HWND>(m_window), nullptr, at.left, at.top, rect.width(), rect.height(),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    window().dispatch_resize_event(slint::LogicalSize(
        {static_cast<float>(rect.width() / m_scale), static_cast<float>(rect.height() / m_scale)}));
    request_redraw();
}

void BarWindow::resizeTarget(std::int32_t width, std::int32_t height)
{
    // The DIB only grows: a bar changing length frame by frame draws into the one it has (present() copies
    // the rows it uses). The surface has the exact size.
    if (m_dc != nullptr && width <= m_targetWidth && height <= m_targetHeight)
    {
        m_surface.resize(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), m_factor);
        return;
    }
    const std::int32_t dibWidth = std::max(width, m_targetWidth);
    const std::int32_t dibHeight = std::max(height, m_targetHeight);
    releaseTarget();
    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize = sizeof(bitmap.bmiHeader);
    bitmap.bmiHeader.biWidth = dibWidth;
    bitmap.bmiHeader.biHeight = -dibHeight; // top-down
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    bitmap.bmiHeader.biCompression = BI_RGB;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP section = CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, &m_bits, nullptr, 0);
    if (dc == nullptr || section == nullptr)
    {
        log::error("bar window: cannot create a {}x{} surface", dibWidth, dibHeight);
        if (section != nullptr)
        {
            DeleteObject(section);
        }
        if (dc != nullptr)
        {
            DeleteDC(dc);
        }
        m_bits = nullptr;
        return;
    }
    m_old = SelectObject(dc, section);
    m_dc = dc;
    m_bitmap = section;
    m_targetWidth = dibWidth;
    m_targetHeight = dibHeight;
    m_surface.resize(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), m_factor);
}

void BarWindow::releaseTarget() noexcept
{
    if (m_dc != nullptr)
    {
        SelectObject(static_cast<HDC>(m_dc), static_cast<HGDIOBJ>(m_old));
        DeleteDC(static_cast<HDC>(m_dc));
        m_dc = nullptr;
    }
    if (m_bitmap != nullptr)
    {
        DeleteObject(static_cast<HBITMAP>(m_bitmap));
        m_bitmap = nullptr;
    }
    m_bits = nullptr;
    m_targetWidth = 0;
    m_targetHeight = 0;
}

void BarWindow::render()
{
    m_redrawPending = false;
    if (!m_visible || m_bits == nullptr || m_surface.width() == 0)
    {
        return;
    }
    m_painting = true;
    m_surface.paint(
        [this](std::span<slint::Rgb8Pixel> buffer, std::size_t stride) {
            [[maybe_unused]] const auto region = m_renderer.render(buffer, stride);
        },
        m_translucent && m_matte, [this](bool white) { m_matte(white); });
    m_painting = false;
    present();
    // A bar as long as what it shows follows it (an app opens, the tray grows), smoothly.
    if (m_config.length.fit && m_contentLength && std::abs(m_contentLength() - m_placedContent) >= 1.0)
    {
        growTo(m_contentLength());
    }
}

void BarWindow::setGlass(Glass glass)
{
    m_glass = std::move(glass);
    glassChanged();
}

void BarWindow::glassChanged()
{
    m_glassRect = {};
    m_glassPixels.clear();
    request_redraw();
}

void BarWindow::present()
{
    auto pixels = m_surface.pixels();
    const std::size_t width = m_surface.width();
    const std::size_t height = m_surface.height();
    std::vector<std::uint32_t> frosted;
    if (m_glass && m_layered)
    {
        if (m_glassRect != m_rect)
        {
            m_glassRect = m_rect;
            m_glassPixels = m_glass(m_rect);
        }
        if (m_glassPixels.size() == pixels.size() && pixels.size() == width * height)
        {
            // What the bar leaves clear within its shape shows the wallpaper behind it, blurred.
            frosted.resize(pixels.size());
            const double radius = m_config.radius * m_scale;
            const auto corner = static_cast<std::size_t>(std::ceil(radius));
            for (std::size_t y = 0; y < height; ++y)
            {
                const bool cornerRow = y < corner || y + corner >= height;
                for (std::size_t x = 0; x < width; ++x)
                {
                    const std::size_t at = (y * width) + x;
                    const std::uint32_t over = pixels[at];
                    const std::uint32_t under = m_glassPixels[at];
                    std::uint32_t cover = 255;
                    if (cornerRow && (x < corner || x + corner >= width))
                    {
                        cover = static_cast<std::uint32_t>(
                            std::lround(255.0 * roundedCover(static_cast<double>(x), static_cast<double>(y),
                                                             static_cast<double>(width),
                                                             static_cast<double>(height), radius)));
                    }
                    const std::uint32_t alpha = over >> 24U;
                    const std::uint32_t rest = cover > alpha ? cover - alpha : 0;
                    const auto channel = [&](unsigned shift) {
                        return std::min<std::uint32_t>(
                            255,
                            ((over >> shift) & 0xFFU) + ((((under >> shift) & 0xFFU) * rest) + 127U) / 255U);
                    };
                    frosted[at] =
                        ((alpha + rest) << 24U) | (channel(16) << 16U) | (channel(8) << 8U) | channel(0);
                }
            }
            pixels = frosted;
        }
    }
    const auto stride = static_cast<std::size_t>(m_targetWidth);
    if (width == 0 || width > stride || std::cmp_greater(height, m_targetHeight) ||
        pixels.size() < width * height)
    {
        return;
    }
    // Row by row: the DIB may be wider than the bar is now (resizeTarget). Windows lets the mouse through a
    // quite clear pixel of a layered window: on a bar without a color of its own the hollow of an icon was
    // not part of the button, and the strip left of a tucked one would not feel the mouse. None is quite
    // clear.
    const std::span bits(static_cast<std::uint32_t*>(m_bits),
                         stride * static_cast<std::size_t>(m_targetHeight));
    for (std::size_t y = 0; y < height; ++y)
    {
        std::ranges::transform(
            pixels.subspan(y * width, width), bits.subspan(y * stride, width).begin(),
            [this](std::uint32_t pixel) { return m_layered && (pixel >> 24U) == 0 ? 0x01000000U : pixel; });
    }
    const auto hwnd = static_cast<HWND>(m_window);
    if (m_layered)
    {
        show();
        return;
    }
    InvalidateRect(hwnd, nullptr, FALSE); // WM_PAINT copies the premultiplied pixels over the backdrop
}

void BarWindow::show()
{
    if (!m_layered || m_dc == nullptr)
    {
        return;
    }
    const bar::Rect at = currentRect();
    POINT position{at.left, at.top};
    SIZE extent{m_rect.width(), m_rect.height()};
    POINT origin{0, 0};
    const double there = m_fades ? easeOut(std::clamp(m_reveal, 0.0, 1.0)) : 1.0;
    BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>(std::lround(there * 255.0)), AC_SRC_ALPHA};
    UpdateLayeredWindow(static_cast<HWND>(m_window), nullptr, &position, &extent, static_cast<HDC>(m_dc),
                        &origin, 0, &blend, ULW_ALPHA);
}

void BarWindow::applyBackdrop()
{
    const auto hwnd = static_cast<HWND>(m_window);
    const DWM_WINDOW_CORNER_PREFERENCE corners = m_config.radius > 0 ? DWMWCP_ROUND : DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
    const MARGINS everywhere{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd, &everywhere);
    // Mica too: DWM's system backdrop shows only while the window has the focus, and a bar never
    // has it (seen on a real desktop: a flat, light surface). Acrylic under a thick theme tint
    // (drawn by Slint, see BarApp) gives the same look and keeps it.
    const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): GetProcAddress's contract
    const auto setComposition =
        reinterpret_cast<SetCompositionFn>(GetProcAddress(user32, "SetWindowCompositionAttribute"));
    if (setComposition == nullptr)
    {
        log::warn("bar: acrylic is not available on this Windows; the tint is drawn alone");
        return;
    }
    AccentPolicy accent;
    accent.state = kAccentAcrylic;
    accent.gradient = 0x01000000; // the tint is ours (Slint draws it): DWM adds none
    CompositionData data{kAccentPolicyAttribute, &accent, sizeof(accent)};
    setComposition(hwnd, &data);
}

slint::LogicalPosition BarWindow::logical(std::int32_t x, std::int32_t y) const
{
    return slint::LogicalPosition({static_cast<float>(x / m_scale), static_cast<float>(y / m_scale)});
}

void BarWindow::notified(unsigned what, std::intptr_t parameter)
{
    const auto hwnd = static_cast<HWND>(m_window);
    if (what == ABN_POSCHANGED)
    {
        place();
    }
    else if (what == ABN_FULLSCREENAPP)
    {
        // A fullscreen app (a game, a video) on our monitor: step behind it until it leaves.
        const bool opening = parameter != 0;
        const bool ours = MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTONULL) ==
                          static_cast<HMONITOR>(m_monitor);
        if (opening && ours)
        {
            m_besideFullscreen = true;
            SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        else if (!opening && m_besideFullscreen)
        {
            m_besideFullscreen = false;
            m_sawFullscreen = false;
            SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
    }
}

void BarWindow::tellPointer(Pointer::Kind kind, bool right, std::int32_t clientX, std::int32_t clientY)
{
    POINT at{clientX, clientY};
    ClientToScreen(static_cast<HWND>(m_window), &at);
    const auto taker = m_taker; // it may take itself away
    taker({kind, right, at.x, at.y});
}

void BarWindow::restyle(const domain::BarConfig& config)
{
    m_config = config;
    const auto kind = m_config.background.kind;
    m_translucent = kind != domain::BarBackground::Kind::Solid || m_config.radius > 0 ||
                    m_config.background.opacity.value_or(1.0) < 1.0;
    // In somebody's hand: nothing is asked of the shell (every window would move at each step). The strip it
    // holds is worked out again when the bar is made anew, as it was let go of.
    if (m_config.mode == domain::BarMode::Reserve && m_space && !m_space->granted().empty() && !m_autohide)
    {
        const bar::Rect held = m_space->granted();
        bar::Rect strip = bar::reservation(m_config, m_screen, m_scale);
        const auto shift = [&](std::int32_t dx, std::int32_t dy) {
            strip = {strip.left + dx, strip.top + dy, strip.right + dx, strip.bottom + dy};
        };
        switch (m_config.position)
        {
        case domain::BarPosition::Top:
            shift(0, held.top - m_screen.top);
            break;
        case domain::BarPosition::Bottom:
            shift(0, held.bottom - m_screen.bottom);
            break;
        case domain::BarPosition::Left:
            shift(held.left - m_screen.left, 0);
            break;
        case domain::BarPosition::Right:
            shift(held.right - m_screen.right, 0);
            break;
        }
        m_area = strip;
    }
    m_placedContent = m_config.length.fit && m_contentLength ? m_contentLength() : 0.0;
    m_shownContent = m_placedContent;
    m_growing = false;
    m_glassRect = {}; // its corners may be others
    reshape();
    request_redraw();
}

std::intptr_t BarWindow::handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam)
{
    const auto hwnd = static_cast<HWND>(m_window);
    const auto pointer = [&](std::intptr_t value) {
        return logical(GET_X_LPARAM(value), GET_Y_LPARAM(value));
    };
    switch (message)
    {
    case WM_TIMER:
        if (wParam == kRegisterTimer)
        {
            KillTimer(hwnd, kRegisterTimer);
            place();
        }
        else if (wParam == kStripTimer)
        {
            KillTimer(hwnd, kStripTimer);
            checkStrip();
        }
        else if (wParam == kTuckTimer)
        {
            KillTimer(hwnd, kTuckTimer);
            POINT cursor{};
            RECT now{};
            GetCursorPos(&cursor);
            GetWindowRect(hwnd, &now);
            if (m_autohide && !m_tucked)
            {
                if (m_holds > 0)
                {
                    SetTimer(hwnd, kTuckTimer, kTuckDelayMs, nullptr); // a menu of it is open
                }
                else if (PtInRect(&now, cursor) == FALSE)
                {
                    tuck();
                }
                else if (!m_trackingMouse)
                {
                    // Over a clear part of the bar, which the mouse goes through: no message says when it
                    // leaves.
                    SetTimer(hwnd, kTuckTimer, kTuckDelayMs, nullptr);
                }
            }
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(hwnd, &paint);
        if (!m_layered && m_dc != nullptr)
        {
            BitBlt(dc, 0, 0, m_rect.width(), m_rect.height(), static_cast<HDC>(m_dc), 0, 0, SRCCOPY);
        }
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_SETCURSOR:
        if (m_taker && LOWORD(lParam) == HTCLIENT)
        {
            return TRUE; // the one who edits the bar says which
        }
        break;
    case WM_MOUSEMOVE:
        if (m_tucked)
        {
            untuck(); // also while it slides away
        }
        if (!m_trackingMouse)
        {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            m_trackingMouse = TrackMouseEvent(&track) != FALSE;
        }
        if (m_taker)
        {
            tellPointer(Pointer::Kind::Move, false, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        }
        window().dispatch_pointer_move_event(pointer(lParam));
        return 0;
    case WM_CAPTURECHANGED:
        // Another window took the mouse with a button down here: nothing stays pressed.
        if (std::exchange(m_pressed, false) && !m_taker)
        {
            window().dispatch_pointer_exit_event();
        }
        return 0;
    case WM_MOUSELEAVE:
        m_trackingMouse = false;
        if (m_taker)
        {
            tellPointer(Pointer::Kind::Leave, false, -1, -1);
            return 0;
        }
        if (m_autohide && !m_tucked)
        {
            SetTimer(hwnd, kTuckTimer, kTuckDelayMs, nullptr);
        }
        window().dispatch_pointer_exit_event();
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN: {
        // Whatever is open closes, unless it is the menu of the very button pressed (it closes itself).
        POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ClientToScreen(hwnd, &at);
        MenuWindow::pressed(at.x, at.y);
        SetCapture(hwnd);
        m_pressed = true;
        if (m_taker)
        {
            tellPointer(Pointer::Kind::Down, message == WM_RBUTTONDOWN, GET_X_LPARAM(lParam),
                        GET_Y_LPARAM(lParam));
            return 0;
        }
        window().dispatch_pointer_press_event(
            pointer(lParam), message == WM_LBUTTONDOWN   ? slint::PointerEventButton::Left
                             : message == WM_RBUTTONDOWN ? slint::PointerEventButton::Right
                                                         : slint::PointerEventButton::Middle);
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP: {
        m_pressed = false;
        ReleaseCapture();
        if (m_taker)
        {
            tellPointer(Pointer::Kind::Up, message == WM_RBUTTONUP, GET_X_LPARAM(lParam),
                        GET_Y_LPARAM(lParam));
            return 0;
        }
        g_contextTaken = false;
        window().dispatch_pointer_release_event(
            pointer(lParam), message == WM_LBUTTONUP   ? slint::PointerEventButton::Left
                             : message == WM_RBUTTONUP ? slint::PointerEventButton::Right
                                                       : slint::PointerEventButton::Middle);
        POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ClientToScreen(hwnd, &at);
        if (message == WM_RBUTTONUP && !g_contextTaken && m_onContext)
        {
            m_onContext(at.x, at.y);
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (m_taker)
        {
            return 0;
        }
        // Whole notches: a touchpad sends many small ones, and each counted as one (the volume went to an
        // end).
        m_wheel += GET_WHEEL_DELTA_WPARAM(wParam);
        const int notches = m_wheel / WHEEL_DELTA;
        m_wheel -= notches * WHEEL_DELTA;
        if (notches != 0)
        {
            POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd, &at);
            window().dispatch_pointer_scroll_event(logical(at.x, at.y), 0.0F,
                                                   static_cast<float>(notches) * 40.0F);
        }
        return 0;
    }
    case WM_DPICHANGED:
    case WM_DISPLAYCHANGE:
        place();
        return 0;
    case WM_SETTINGCHANGE:
        if (wParam == SPI_SETWORKAREA && m_config.mode == domain::BarMode::Float)
        {
            place(); // a floating bar follows the work area
        }
        else if (wParam == SPI_SETWORKAREA && m_config.mode == domain::BarMode::Reserve && m_space &&
                 !m_space->granted().empty())
        {
            SetTimer(hwnd, kStripTimer, kStripCheckMs, nullptr); // Explorer worked it out again: still clear?
        }

        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace rmw::barapp
