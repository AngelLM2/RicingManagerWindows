#include "rmw/platform/Veil.hpp"

#include "rmw/base/Log.hpp"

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
};

namespace
{

constexpr const wchar_t* kClassName = L"RicingManagerWindows.Veil";
constexpr auto kFade = 460ms;

// One monitor's picture, and the window that shows it.
struct Pane
{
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

void pump()
{
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE)
    {
        DispatchMessageW(&message);
    }
}

// The thread of a veil.
void run(const std::shared_ptr<Veil::Shared>& shared)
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

    std::vector<Pane> panes(monitors.size()); // they stay where they are: their windows point at them
    HDC screen = GetDC(nullptr);
    bool good = screen != nullptr && !panes.empty();
    for (std::size_t i = 0; i < monitors.size() && good; ++i)
    {
        const RECT& at = monitors[i];
        Pane& pane = panes[i];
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
        const RECT& at = monitors[i];
        Pane& pane = panes[i];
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

    Clock::time_point fading{};
    while (good)
    {
        pump();
        const auto now = Clock::now();
        bool begins = false;
        {
            const std::scoped_lock lock(shared->mutex);
            begins = now >= shared->until;
        }
        if (begins && fading == Clock::time_point{})
        {
            fading = now;
        }
        if (fading != Clock::time_point{})
        {
            const double part =
                std::chrono::duration<double>(now - fading) / std::chrono::duration<double>(kFade);
            if (part >= 1.0)
            {
                break;
            }
            const double left = (1.0 - part) * (1.0 - part); // quick at first
            for (const Pane& pane : panes)
            {
                SetLayeredWindowAttributes(pane.window, 0, static_cast<BYTE>(std::lround(left * 255.0)),
                                           LWA_ALPHA);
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
        shared->wake.wait_for(lock, 25ms, [&] { return Clock::now() >= shared->until; });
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

std::unique_ptr<Veil> Veil::cover(std::chrono::milliseconds most)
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
    try
    {
        std::thread([shared] {
            try
            {
                run(shared);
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

} // namespace rmw::platform
