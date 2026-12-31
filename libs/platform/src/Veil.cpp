#include "rmw/platform/Veil.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/platform/NativeTaskbar.hpp"

#include <windows.h>

#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

namespace rmw::platform
{

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct Veil::Shared
{
    std::mutex mutex;
    std::condition_variable wake;
    bool ready = false; // it covers the screen, or never will
    bool covers = false;
    Clock::time_point until; // when it starts to fade
    std::vector<void*> away; // Windows' taskbars that stay hidden; as it was made
};

namespace
{

constexpr const wchar_t* kClassName = L"RicingManagerWindows.Veil";
constexpr auto kFade = 460ms;
constexpr auto kOpens = 820ms;

// One monitor's picture (or half of it), and the window that shows it.
struct Pane
{
    RECT at{};
    int side = 0; // of a curtain: -1 its left half, 1 the right one
    HWND window = nullptr;
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ old = nullptr;
    int width = 0;
    int height = 0;
};

LRESULT CALLBACK paneProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    const auto* pane = reinterpret_cast<const Pane*>(
        GetWindowLongPtrW(hwnd, GWLP_USERDATA)); // NOLINT(performance-no-int-to-ptr)
    switch (message)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(hwnd, &paint);
        if (pane != nullptr && dc != nullptr)
        {
            BitBlt(dc, 0, 0, pane->width, pane->height, pane->dc, 0, 0, SRCCOPY);
        }
        EndPaint(hwnd, &paint);
        return 0;
    }
    default:
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

BOOL CALLBACK addMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM list)
{
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info) != FALSE)
    {
        reinterpret_cast<std::vector<RECT>*>(list)->push_back(
            info.rcMonitor); // NOLINT(performance-no-int-to-ptr)
    }
    return TRUE;
}

void drop(Pane& pane)
{
    if (pane.window != nullptr)
    {
        SetWindowLongPtrW(pane.window, GWLP_USERDATA, 0);
        DestroyWindow(pane.window);
    }
    if (pane.dc != nullptr)
    {
        SelectObject(pane.dc, pane.old);
        DeleteDC(pane.dc);
    }
    if (pane.bitmap != nullptr)
    {
        DeleteObject(pane.bitmap);
    }
    pane = {};
}

// 0..1, slow at both ends.
double eased(double part) noexcept
{
    return part < 0.5 ? 4.0 * part * part * part : 1.0 - (std::pow((-2.0 * part) + 2.0, 3.0) / 2.0);
}

// What is left of a pane when `part` of the change has come through. Windows takes the region over.
HRGN leftOf(const Pane& pane, VeilEffect effect, double part, POINT from)
{
    const auto whole = [](double length) { return static_cast<int>(std::lround(length)); };
    if (effect == VeilEffect::Grow)
    {
        const double x = from.x - pane.at.left;
        const double y = from.y - pane.at.top;
        // To the farthest of its corners.
        const double farthest = std::hypot(std::max(std::abs(x), std::abs(pane.width - x)),
                                           std::max(std::abs(y), std::abs(pane.height - y)));
        const double r = farthest * eased(part) * 1.02;
        HRGN region = CreateRectRgn(0, 0, pane.width, pane.height);
        HRGN hole = CreateEllipticRgn(whole(x - r), whole(y - r), whole(x + r) + 1, whole(y + r) + 1);
        CombineRgn(region, region, hole, RGN_DIFF);
        DeleteObject(hole);
        return region;
    }
    // A wave that goes by, from the left.
    const double swell = pane.height * 0.055;
    const double edge = (-swell * 1.6) + ((pane.width + (swell * 3.2)) * eased(part));
    std::vector<POINT> points;
    constexpr int kSteps = 72;
    for (int i = 0; i <= kSteps; ++i)
    {
        const double down = static_cast<double>(i) / kSteps;
        const double x = edge + (swell * std::sin((down * 7.4) + (part * 6.0))) +
                         (swell * 0.45 * std::sin((down * 15.0) - (part * 9.0)));
        points.push_back({whole(x), whole(down * pane.height)});
    }
    points.push_back({pane.width + 4, pane.height});
    points.push_back({pane.width + 4, 0});
    return CreatePolygonRgn(points.data(), static_cast<int>(points.size()), WINDING);
}

// `part` 0..1 of the way.
void let(const Pane& pane, VeilEffect effect, double part, POINT from)
{
    if (effect == VeilEffect::Fade)
    {
        const double left = (1.0 - part) * (1.0 - part); // quick at first
        SetLayeredWindowAttributes(pane.window, 0, static_cast<BYTE>(std::lround(left * 255.0)), LWA_ALPHA);
        return;
    }
    if (effect == VeilEffect::Curtain)
    {
        // Each half goes to its side, and is not seen on the monitor beside this one.
        const int gone = static_cast<int>(std::lround(eased(part) * (pane.width + 2)));
        HRGN region = pane.side < 0 ? CreateRectRgn(gone, 0, pane.width, pane.height)
                                    : CreateRectRgn(0, 0, pane.width - gone, pane.height);
        SetWindowRgn(pane.window, region, FALSE);
        SetWindowPos(pane.window, nullptr, pane.at.left + (pane.side * gone), pane.at.top, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
        return;
    }
    SetWindowRgn(pane.window, leftOf(pane, effect, part, from), FALSE);
}

void pump()
{
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE)
    {
        DispatchMessageW(&message);
    }
}

// The thread of a veil.
void run(const std::shared_ptr<Veil::Shared>& shared, VeilEffect effect)
{
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); // the screen's own pixels
    std::vector<RECT> monitors;
    EnumDisplayMonitors(nullptr, nullptr, &addMonitor, reinterpret_cast<LPARAM>(&monitors));
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &paneProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = kClassName;
    RegisterClassExW(&windowClass); // fails harmlessly when it already exists

    std::vector<Pane> panes; // they stay where they are: their windows point at them
    for (const RECT& monitor : monitors)
    {
        Pane pane;
        pane.at = monitor;
        if (effect == VeilEffect::Curtain)
        {
            const LONG middle = (monitor.left + monitor.right) / 2;
            Pane right = pane;
            pane.at.right = middle;
            pane.side = -1;
            right.at.left = middle;
            right.side = 1;
            panes.push_back(right);
        }
        panes.push_back(pane);
    }
    HDC screen = GetDC(nullptr);
    bool good = screen != nullptr && !panes.empty();
    for (std::size_t i = 0; i < panes.size() && good; ++i)
    {
        Pane& pane = panes[i];
        const RECT& at = pane.at;
        pane.width = at.right - at.left;
        pane.height = at.bottom - at.top;
        pane.dc = CreateCompatibleDC(screen);
        pane.bitmap = CreateCompatibleBitmap(screen, pane.width, pane.height);
        good = pane.dc != nullptr && pane.bitmap != nullptr;
        if (good)
        {
            pane.old = SelectObject(pane.dc, pane.bitmap);
            good = BitBlt(pane.dc, 0, 0, pane.width, pane.height, screen, at.left, at.top,
                          SRCCOPY | CAPTUREBLT) != FALSE;
        }
    }
    if (screen != nullptr)
    {
        ReleaseDC(nullptr, screen);
    }
    for (std::size_t i = 0; i < panes.size() && good; ++i)
    {
        Pane& pane = panes[i];
        const RECT& at = pane.at;
        pane.window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT |
                                          WS_EX_NOACTIVATE,
                                      kClassName, L"", WS_POPUP, at.left, at.top, pane.width, pane.height,
                                      nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        good = pane.window != nullptr;
        if (good)
        {
            SetWindowLongPtrW(pane.window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&pane));
            SetLayeredWindowAttributes(pane.window, 0, 255, LWA_ALPHA);
            ShowWindow(pane.window, SW_SHOWNOACTIVATE);
            UpdateWindow(pane.window);
        }
    }
    if (good)
    {
        DwmFlush(); // on the screen before anything changes under it
    }
    {
        const std::scoped_lock lock(shared->mutex);
        shared->ready = true;
        shared->covers = good;
    }
    shared->wake.notify_all();

    bool put = false;
    const auto keepAway = [&] {
        for (void* const window : shared->away)
        {
            const auto taskbar = static_cast<HWND>(window);
            if (IsWindowVisible(taskbar) != FALSE && FindWindowW(kBarWindowClass, nullptr) != nullptr)
            {
                ShowWindowAsync(taskbar, SW_HIDE);
                put = true;
            }
        }
    };
    Clock::time_point fading{};
    POINT from{};
    while (good)
    {
        pump();
        keepAway();
        const auto now = Clock::now();
        bool begins = false;
        {
            const std::scoped_lock lock(shared->mutex);
            begins = now >= shared->until;
        }
        if (begins && fading == Clock::time_point{})
        {
            fading = now;
            GetCursorPos(&from);
        }
        if (fading != Clock::time_point{})
        {
            const std::chrono::duration<double> whole = effect == VeilEffect::Fade ? kFade : kOpens;
            const double part = std::chrono::duration<double>(now - fading) / whole;
            if (part >= 1.0)
            {
                break;
            }
            for (const Pane& pane : panes)
            {
                let(pane, effect, part, from);
            }
            if (FAILED(DwmFlush()))
            {
                std::this_thread::sleep_for(15ms);
            }
            continue;
        }
        // What is new on the screen (the bars) comes over it otherwise.
        for (const Pane& pane : panes)
        {
            SetWindowPos(pane.window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        std::unique_lock lock(shared->mutex);
        shared->wake.wait_for(lock, 12ms, [&] { return Clock::now() >= shared->until; });
    }
    if (put && FindWindowW(kBarWindowClass, nullptr) == nullptr)
    {
        showNativeTaskbars(); // there is no bar in its place after all
    }
    for (Pane& pane : panes)
    {
        drop(pane);
    }
}

} // namespace

Veil::Veil(std::shared_ptr<Shared> shared)
    : m_shared(std::move(shared))
{
}

std::unique_ptr<Veil> Veil::cover(VeilEffect effect, std::vector<void*> away, std::chrono::milliseconds most)
{
    BOOL animations = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) == FALSE || animations == FALSE)
    {
        return nullptr;
    }
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&state)) &&
        (state == QUNS_NOT_PRESENT || state == QUNS_BUSY || state == QUNS_RUNNING_D3D_FULL_SCREEN ||
         state == QUNS_PRESENTATION_MODE))
    {
        return nullptr;
    }
    auto shared = std::make_shared<Shared>();
    shared->until = Clock::now() + most;
    shared->away = std::move(away);
    try
    {
        std::thread([shared, effect] {
            try
            {
                run(shared, effect);
            }
            catch (const std::exception& e)
            {
                log::warn("veil: {}", e.what());
                const std::scoped_lock lock(shared->mutex);
                shared->ready = true;
                shared->wake.notify_all();
            }
        }).detach();
    }
    catch (const std::system_error& e)
    {
        log::warn("veil: no thread: {}", e.what());
        return nullptr;
    }
    std::unique_lock lock(shared->mutex);
    if (!shared->wake.wait_for(lock, 600ms, [&] { return shared->ready; }))
    {
        shared->until = Clock::now(); // too slow to be of use: it goes as soon as it comes
        return nullptr;
    }
    if (!shared->covers)
    {
        return nullptr;
    }
    lock.unlock();
    return std::unique_ptr<Veil>(new Veil(std::move(shared)));
}

void Veil::lift(std::chrono::milliseconds after)
{
    m_told = true;
    {
        const std::scoped_lock lock(m_shared->mutex);
        m_shared->until = std::min(m_shared->until, Clock::now() + after);
    }
    m_shared->wake.notify_all();
}

Veil::~Veil()
{
    if (!m_told)
    {
        lift(0ms);
    }
}

void placeOver(void* window, int x, int y, int width, int height, unsigned flags) noexcept
{
    const auto hwnd = static_cast<HWND>(window);
    HWND veil = nullptr; // the lowest of its panes
    for (HWND pane = FindWindowExW(nullptr, nullptr, kClassName, nullptr); pane != nullptr;
         pane = FindWindowExW(nullptr, pane, kClassName, nullptr))
    {
        if (IsWindowVisible(pane) != FALSE)
        {
            veil = pane;
        }
    }
    // (Gone in the meantime, it is nothing to be under.)
    if (veil != nullptr && (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0 &&
        SetWindowPos(hwnd, veil, x, y, width, height, flags) != FALSE)
    {
        return;
    }
    SetWindowPos(hwnd, HWND_TOPMOST, x, y, width, height, flags);
}

} // namespace rmw::platform
