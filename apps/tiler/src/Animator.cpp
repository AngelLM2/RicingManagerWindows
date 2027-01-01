#include "Animator.hpp"

#include <windows.h>

#include <dwmapi.h>

#include <algorithm>
#include <cmath>

namespace rmw::tilerapp
{
namespace
{

constexpr std::int64_t kMinFrame100ns = 41'667;  // 240 Hz
constexpr std::int64_t kMaxFrame100ns = 166'667; // 60 Hz

// One refresh of the screen, in 100 ns units (what DWM composes at); 60 Hz when it does not say.
std::int64_t refreshPeriod() noexcept
{
    DWM_TIMING_INFO timing{};
    timing.cbSize = sizeof(timing);
    LARGE_INTEGER frequency{};
    if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &timing)) && timing.qpcRefreshPeriod > 0 &&
        QueryPerformanceFrequency(&frequency) != FALSE && frequency.QuadPart > 0)
    {
        const auto period =
            static_cast<std::int64_t>((static_cast<double>(timing.qpcRefreshPeriod) * 10'000'000.0) /
                                      static_cast<double>(frequency.QuadPart));
        return std::clamp(period, kMinFrame100ns, kMaxFrame100ns);
    }
    return kMaxFrame100ns;
}

} // namespace

Animator::Animator(void* done, std::uint32_t message)
    : m_done(done)
    , m_message(message)
    , m_timer(
          CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS))
    , m_frame100ns(refreshPeriod())
    , m_thread([this](const std::stop_token& stop) { run(stop); })
{
}

Animator::~Animator()
{
    m_thread.request_stop();
    m_wake.notify_all();
    if (m_thread.joinable())
    {
        m_thread.join();
    }
    if (m_timer != nullptr)
    {
        CloseHandle(m_timer);
    }
}

void Animator::start(const std::vector<Move>& moves, std::chrono::milliseconds duration)
{
    if (moves.empty())
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    {
        const std::scoped_lock lock(m_mutex);
        for (const auto& move : moves)
        {
            const tiling::WindowId id = idOf(move.window);
            std::erase_if(m_running, [&](const Running& running) { return idOf(running.move.window) == id; });
            const std::int32_t width = move.from.width();
            const std::int32_t height = move.from.height();
            m_running.push_back({move, now, duration, width, height, {}});
        }
    }
    m_wake.notify_all();
}

void Animator::cancel(tiling::WindowId window)
{
    {
        const std::scoped_lock lock(m_mutex);
        std::erase_if(m_running, [&](const Running& running) { return idOf(running.move.window) == window; });
    }
    letStepOut();
}

void Animator::cancelAll()
{
    {
        const std::scoped_lock lock(m_mutex);
        m_running.clear();
    }
    letStepOut();
}

void Animator::letStepOut()
{
    // A step worked out just before may still be on its way to its window: whoever places the window next
    // comes after it. (The step once came last, and a window that was given back stayed where it was being
    // taken.)
    const std::scoped_lock out(m_stepping);
}

bool Animator::moving(tiling::WindowId window) const
{
    const std::scoped_lock lock(m_mutex);
    return std::ranges::any_of(m_running,
                               [&](const Running& running) { return idOf(running.move.window) == window; });
}

std::optional<tiling::Rect> Animator::destination(tiling::WindowId window) const
{
    const std::scoped_lock lock(m_mutex);
    const auto found = std::ranges::find_if(
        m_running, [&](const Running& running) { return idOf(running.move.window) == window; });
    return found != m_running.end() ? std::optional(found->move.to) : std::nullopt;
}

void Animator::run(const std::stop_token& stop)
{
    struct Step
    {
        HWND window = nullptr;
        tiling::Rect outer; // the whole window, its invisible borders too
        bool size = false;
    };
    std::vector<Step> steps;
    std::unique_lock lock(m_mutex);
    while (!stop.stop_requested())
    {
        if (!m_wake.wait(lock, stop, [this] { return !m_running.empty(); }))
        {
            break; // asked to stop
        }
        const auto now = std::chrono::steady_clock::now();
        steps.clear();
        bool ended = false;
        for (auto it = m_running.begin(); it != m_running.end();)
        {
            const double t = it->duration.count() <= 0
                                 ? 1.0
                                 : std::chrono::duration<double, std::milli>(now - it->start).count() /
                                       static_cast<double>(it->duration.count());
            const tiling::Rect frame = tiling::slideFrame(it->move.from, it->move.to, t);
            const Insets& around = it->move.insets;
            const tiling::Rect outer{frame.left - around.left, frame.top - around.top,
                                     frame.right + around.right, frame.bottom + around.bottom};
            // The last step always goes out; one in between only when the app has got to the one before.
            if (t >= 1.0 || it->pace.ready(it->move.window, outer))
            {
                const bool resize = frame.width() != it->width || frame.height() != it->height;
                it->width = frame.width();
                it->height = frame.height();
                steps.push_back({static_cast<HWND>(it->move.window), outer, resize || t >= 1.0});
            }
            if (t >= 1.0)
            {
                it = m_running.erase(it);
                ended = true;
            }
            else
            {
                ++it;
            }
        }
        const bool idle = m_running.empty();
        {
            const std::scoped_lock out(m_stepping); // taken before the other is let go (see letStepOut)
            lock.unlock();
            for (const Step& step : steps)
            {
                const tiling::Rect& to = step.outer;
                SetWindowPos(step.window, nullptr, to.left, to.top, to.width(), to.height(),
                             SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS |
                                 (step.size ? 0U : static_cast<UINT>(SWP_NOSIZE)));
                nudge(step.window);
            }
        }
        if (ended && idle && m_done != nullptr)
        {
            PostMessageW(static_cast<HWND>(m_done), m_message, 0, 0);
        }
        waitFrame();
        lock.lock();
    }
}

void Animator::waitFrame()
{
    // As the screen is composed: a timer of the same length drifts against it, and a step now and then shows
    // twice or not at all. Where nothing is composed (a remote session), it comes back at once: the timer
    // then.
    const auto from = std::chrono::steady_clock::now();
    if (SUCCEEDED(DwmFlush()) && std::chrono::steady_clock::now() - from > std::chrono::milliseconds(1))
    {
        return;
    }
    if (m_timer != nullptr)
    {
        LARGE_INTEGER due{};
        due.QuadPart = -m_frame100ns; // relative
        if (SetWaitableTimer(m_timer, &due, 0, nullptr, nullptr, FALSE) != FALSE)
        {
            WaitForSingleObject(m_timer, INFINITE);
            return;
        }
    }
    Sleep(static_cast<DWORD>(m_frame100ns / 10'000));
}

} // namespace rmw::tilerapp
