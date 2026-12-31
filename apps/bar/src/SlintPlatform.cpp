#include "SlintPlatform.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <dwmapi.h>

#include <algorithm>
#include <utility>

namespace rmw::barapp
{
namespace
{

constexpr UINT kRunTasks = WM_APP + 1;
constexpr UINT kQuit = WM_APP + 2;
constexpr const wchar_t* kClassName = L"RicingManagerWindows.BarLoop";

using Milliseconds = std::chrono::duration<double, std::milli>;
constexpr Milliseconds kFastest{7.9}; // 125 a second: more is not seen, and we draw on the CPU
constexpr Milliseconds kSlowest{33.0};

// How long the screen shows a frame.
Milliseconds screenRefresh() noexcept
{
    DWM_TIMING_INFO timing{};
    timing.cbSize = sizeof(timing);
    if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &timing)) && timing.rateRefresh.uiNumerator > 0 &&
        timing.rateRefresh.uiDenominator > 0)
    {
        return Milliseconds(1000.0 * timing.rateRefresh.uiDenominator / timing.rateRefresh.uiNumerator);
    }
    return Milliseconds(16.67);
}

} // namespace

struct Win32Platform::Access
{
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<Win32Platform*>( // NOLINT(performance-no-int-to-ptr)
            GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self != nullptr && message == kRunTasks)
        {
            self->runTasks();
            return 0;
        }
        if (self != nullptr && message == kQuit)
        {
            self->m_running = false;
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }
};

Win32Platform::Win32Platform(AdapterFactory factory)
    : m_factory(std::move(factory))
{
    s_current = this;
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &Access::proc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = kClassName;
    RegisterClassExW(&windowClass);
    HWND window = CreateWindowExW(0, kClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    if (window != nullptr)
    {
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }
    m_messages = window;
    m_frameTimer =
        CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (m_frameTimer == nullptr)
    {
        m_frameTimer =
            CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS); // before Windows 10 1803
    }
}

Win32Platform::~Win32Platform()
{
    s_current = nullptr;
    if (m_frameTimer != nullptr)
    {
        CloseHandle(m_frameTimer);
    }
    if (m_messages != nullptr)
    {
        SetWindowLongPtrW(static_cast<HWND>(m_messages), GWLP_USERDATA, 0);
        DestroyWindow(static_cast<HWND>(m_messages));
    }
}

std::unique_ptr<slint::platform::WindowAdapter> Win32Platform::create_window_adapter()
{
    return m_factory();
}

void Win32Platform::watch(void* handle, std::function<void()> wake)
{
    unwatch(handle);
    m_watches.push_back({handle, std::move(wake)});
}

void Win32Platform::unwatch(void* handle)
{
    std::erase_if(m_watches, [&](const Watch& watch) { return watch.handle == handle; });
}

void Win32Platform::everyTurn(std::function<void()> turn, std::chrono::milliseconds period)
{
    m_turn = std::move(turn);
    m_period = period;
}

void Win32Platform::nextFrame(const void* owner, std::function<void()> draw)
{
    cancelFrame(owner);
    m_frames.push_back({owner, std::move(draw)});
    armFrame();
}

void Win32Platform::cancelFrame(const void* owner)
{
    const auto theirs = [&](const Frame& frame) { return frame.owner == owner; };
    std::erase_if(m_frames, theirs);
    std::erase_if(m_due, theirs);
}

void Win32Platform::armFrame()
{
    if (m_frameArmed || m_frames.empty() || m_frameTimer == nullptr)
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - m_paceRead > std::chrono::seconds(10)) // the screen may have changed
    {
        m_paceRead = now;
        m_refresh = screenRefresh();
    }
    // Never faster than what leaves the thread half its time for the rest.
    const Milliseconds period = std::clamp(std::max(m_refresh, m_cost * 2.0), kFastest, kSlowest);
    m_frameDue =
        std::max(now, m_frameDue + std::chrono::duration_cast<std::chrono::steady_clock::duration>(period));
    using Ticks = std::chrono::duration<LONGLONG, std::ratio<1, 10'000'000>>;
    LARGE_INTEGER when{};
    when.QuadPart =
        -std::max<LONGLONG>(1, std::chrono::duration_cast<Ticks>(m_frameDue - now).count()); // from now
    m_frameArmed = SetWaitableTimer(m_frameTimer, &when, 0, nullptr, nullptr, FALSE) != FALSE;
}

void Win32Platform::runFrames()
{
    m_frameArmed = false;
    const auto started = std::chrono::steady_clock::now();
    slint::platform::update_timers_and_animations(); // what is drawn is where it is now, not before the wait
    m_due = std::exchange(m_frames, {});
    while (!m_due.empty())
    {
        const Frame frame = std::move(m_due.front()); // drawing it may take others back (cancelFrame)
        m_due.erase(m_due.begin());
        frame.draw();
    }
    const Milliseconds took = std::chrono::steady_clock::now() - started;
    m_cost = (m_cost * 0.8) + (took * 0.2);
    armFrame();
}

void Win32Platform::run_event_loop()
{
    m_running = true;
    std::vector<HANDLE> handles;
    while (m_running)
    {
        slint::platform::update_timers_and_animations();
        if (m_turn)
        {
            m_turn();
        }
        auto timeout = m_period;
        if (const auto next = slint::platform::duration_until_next_timer_update())
        {
            timeout = std::clamp(*next, std::chrono::milliseconds(0), timeout);
        }
        handles.clear();
        if (m_frameTimer != nullptr)
        {
            handles.push_back(m_frameTimer);
        }
        const std::size_t ours = handles.size();
        for (const auto& watch : m_watches)
        {
            handles.push_back(watch.handle);
        }
        const auto count = static_cast<DWORD>(handles.size());
        const DWORD woken = MsgWaitForMultipleObjectsEx(
            count, handles.data(), static_cast<DWORD>(timeout.count()), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (woken < WAIT_OBJECT_0 + count) // WAIT_OBJECT_0 is 0
        {
            if (woken - WAIT_OBJECT_0 < ours)
            {
                runFrames();
            }
            else
            {
                const auto wake = m_watches[woken - WAIT_OBJECT_0 - ours].wake; // a copy: it may unwatch
                wake();
            }
            // The messages are read below all the same: a handle that stays signaled (a process that
            // ended) would otherwise wake the loop again and again with the quit it posted never read.
        }
        if (woken == WAIT_FAILED)
        {
            log::error("bar loop: wait failed ({})", GetLastError());
            return;
        }
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE)
        {
            if (message.message == WM_QUIT)
            {
                m_running = false;
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
}

void Win32Platform::quit_event_loop()
{
    PostMessageW(static_cast<HWND>(m_messages), kQuit, 0, 0);
}

void Win32Platform::run_in_event_loop(Task task)
{
    {
        const std::scoped_lock lock(m_tasksMutex);
        m_tasks.push_back(std::move(task));
    }
    PostMessageW(static_cast<HWND>(m_messages), kRunTasks, 0, 0);
}

void Win32Platform::runTasks()
{
    std::deque<Task> tasks;
    {
        const std::scoped_lock lock(m_tasksMutex);
        tasks.swap(m_tasks);
    }
    for (auto& task : tasks)
    {
        std::move(task).run();
    }
}

} // namespace rmw::barapp
