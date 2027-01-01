#include "BuddyWindow.hpp"

#include "MouseEar.hpp"
#include "OwnModel.hpp"
#include "ScreenWatch.hpp"
#include "SlintPlatform.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Veil.hpp"

#include <windows.h>

#include <shellscalingapi.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <utility>

namespace rmw::barapp
{
namespace
{

using namespace std::chrono_literals;
namespace buddy = bar::buddy;

constexpr const wchar_t* kClassName = L"RicingManagerWindows.Buddy";
constexpr UINT_PTR kTick = 1;
constexpr UINT kAwayMs = 700;
constexpr float kLargestScale = 3.0F;

float sizeOf(domain::DeskSize size) noexcept
{
    switch (size)
    {
    case domain::DeskSize::Small:
        return 0.86F;
    case domain::DeskSize::Large:
        return 1.72F;
    case domain::DeskSize::Medium:
        break;
    }
    return 1.22F;
}

// What Windows' pointer is now.
struct PointerNow
{
    bool known = false;
    bool shows = false;
    bool waits = false; // something is loading
    bool ours = false;  // one of those that are a dot while the animal is the pointer
};
PointerNow pointerNow() noexcept
{
    CURSORINFO info{};
    info.cbSize = sizeof(info);
    PointerNow now;
    now.known = GetCursorInfo(&info) != FALSE;
    now.shows = now.known && (info.flags & CURSOR_SHOWING) != 0;
    now.waits = now.shows && (info.hCursor == LoadCursorW(nullptr, IDC_WAIT) ||
                              info.hCursor == LoadCursorW(nullptr, IDC_APPSTARTING));
    // (None that shows, on a PC with no mouse: it is the pointer all the same.)
    now.ours = !now.shows || now.waits || info.hCursor == LoadCursorW(nullptr, IDC_ARROW) ||
               info.hCursor == LoadCursorW(nullptr, IDC_HAND);
    return now;
}

// The dot's: dark, and a little of the look's color in it.
domain::Color dotColor(domain::Color accent) noexcept
{
    const auto part = [](std::uint8_t one) { return static_cast<std::uint8_t>(24 + (one / 4)); };
    return {part(accent.r), part(accent.g), part(accent.b), 255};
}

} // namespace

struct BuddyWindow::Access
{
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<BuddyWindow*>( // NOLINT(performance-no-int-to-ptr)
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
            log::error("buddy: window message {}: {}", message, e.what());
            return 0;
        }
    }
};

BuddyWindow::BuddyWindow(domain::BuddySettings settings, domain::Color scarf, bool greets,
                         std::filesystem::path folder)
    : m_settings(std::move(settings))
    , m_scarf(scarf)
    , m_kind(buddy::kindOf(m_settings.kind).value_or(buddy::Kind::Cat))
    , m_mind(m_kind, static_cast<std::uint32_t>(GetTickCount64()))
    , m_companions(companionFolder(folder.parent_path()))
    , m_dot(std::move(folder))
    , m_last(std::chrono::steady_clock::now())
    , m_self(std::make_shared<BuddyWindow*>(this))
{
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &Access::proc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = kClassName;
    RegisterClassExW(&windowClass); // fails harmlessly when it already exists
    HWND hwnd = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, kClassName,
        L"Ricing Manager buddy", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (hwnd == nullptr)
    {
        log::error("buddy: CreateWindowEx failed ({})", GetLastError());
        return;
    }
    m_window = hwnd;
    m_mind.stand(m_settings.pointer ? buddy::Place::Pointer : buddy::Place::Beside);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    look();
    point();
    bringModel();
    if (greets)
    {
        m_mind.become(m_kind);
    }
    using Button = MouseNews::Button;
    const auto of = [](Button button) {
        return button == Button::Right    ? buddy::Button::Right
               : button == Button::Middle ? buddy::Button::Middle
                                          : buddy::Button::Left;
    };
    m_ear = MouseEar::instance().subscribe(
        [this, of](const MouseNews& news) {
            if (m_away)
            {
                return;
            }
            if (news.pressed != Button::None && news.pressed != Button::Other)
            {
                look();
                m_mind.press(of(news.pressed));
                speak(); // heard with the click, not with the next picture
            }
            if (news.released != Button::None)
            {
                m_mind.release(of(news.released));
                speak();
            }
            if (news.wheel != 0.0F)
            {
                m_mind.wheel(news.wheel);
                speak();
            }
            wake();
        },
        true);
    m_volume = std::make_unique<providers::VolumeWatcher>(
        [self = std::weak_ptr<BuddyWindow*>(m_self)](const providers::VolumeState& state) {
            if (!state.device)
            {
                return;
            }
            slint::invoke_from_event_loop([self, state] {
                if (const auto alive = self.lock())
                {
                    (*alive)->m_mind.volume(state.level, state.muted);
                    (*alive)->speak();
                    (*alive)->wake();
                }
            });
        });
    if (m_settings.volume > 0)
    {
        m_voice.prepare(m_kind);
    }
    log::info("buddy: a {} came", m_settings.kind);
    wake();
}

BuddyWindow::~BuddyWindow()
{
    m_self.reset();
    m_volume.reset();
    MouseEar::instance().unsubscribe(m_ear);
    if (auto* loop = Win32Platform::current())
    {
        loop->cancelFrame(this);
    }
    m_dot.leave();
    release();
    if (m_window != nullptr)
    {
        SetWindowLongPtrW(static_cast<HWND>(m_window), GWLP_USERDATA, 0);
        DestroyWindow(static_cast<HWND>(m_window));
    }
    log::info("buddy: it left");
}

void BuddyWindow::wear(const domain::BuddySettings& settings, domain::Color scarf)
{
    if (m_settings == settings && m_scarf == scarf)
    {
        return;
    }
    const bool another = m_settings.kind != settings.kind || m_settings.coat != settings.coat ||
                         m_settings.model != settings.model;
    const bool louder = m_settings.volume != settings.volume;
    const bool resized = m_settings.size != settings.size;
    m_settings = settings;
    m_scarf = scarf;
    m_kind = buddy::kindOf(settings.kind).value_or(buddy::Kind::Cat);
    if ((another || louder) && settings.volume > 0)
    {
        m_voice.prepare(m_kind);
    }
    if (another)
    {
        bringModel();
        m_mind.become(m_kind);
        speak();
    }
    else if (louder)
    {
        m_voice.play(m_kind, {buddy::Sound::TapLeft, 1.0F, 1.0F},
                     static_cast<float>(settings.volume) / 100.0F);
    }
    if (resized)
    {
        m_monitor = nullptr; // its zoom is another
    }
    m_mind.stand(settings.pointer ? buddy::Place::Pointer : buddy::Place::Beside);
    m_dotZoom = 0.0F; // in the color of now
    point();
    wake();
}

void BuddyWindow::point()
{
    if (!m_settings.pointer || m_away || m_unread || m_window == nullptr)
    {
        m_dot.leave();
        m_dotZoom = 0.0F;
        return;
    }
    if (m_dotZoom != m_screenZoom)
    {
        m_dotZoom = m_screenZoom;
        m_dot.wear(m_screenZoom, dotColor(m_scarf));
    }
}

void BuddyWindow::leave()
{
    if (std::exchange(m_shown, false))
    {
        ShowWindow(static_cast<HWND>(m_window), SW_HIDE);
    }
    point();
    SetTimer(static_cast<HWND>(m_window), kTick, kAwayMs, nullptr);
}

void BuddyWindow::wake()
{
    if (m_window != nullptr && !m_framed && !m_away && !m_unread)
    {
        SetTimer(static_cast<HWND>(m_window), kTick, USER_TIMER_MINIMUM, nullptr);
    }
}

void BuddyWindow::look()
{
    POINT at{};
    if (GetCursorPos(&at) == FALSE)
    {
        return; // another desktop is in front (the lock screen, the UAC)
    }
    HMONITOR monitor = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST);
    if (monitor != static_cast<HMONITOR>(m_monitor))
    {
        m_monitor = monitor;
        UINT dpiX = 96;
        UINT dpiY = 96;
        if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)))
        {
            dpiX = 96;
        }
        m_screenZoom = static_cast<float>(dpiX) / 96.0F;
        const float zoom = std::min(sizeOf(m_settings.size) * m_screenZoom, kLargestScale);
        if (zoom != m_zoom)
        {
            m_zoom = zoom;
            m_mind.come(static_cast<float>(at.x) / m_zoom, static_cast<float>(at.y) / m_zoom);
        }
    }
    m_drawnX = at.x;
    m_drawnY = at.y;
    m_mind.pointer(static_cast<float>(at.x) / m_zoom, static_cast<float>(at.y) / m_zoom);
}

void BuddyWindow::speak()
{
    const bool own = m_settings.kind == domain::kOwnBuddy;
    for (const buddy::Heard& heard : m_mind.heard())
    {
        // (What the person's own model says nobody knows: it only clicks.)
        if (own && (heard.sound == buddy::Sound::Voice || heard.sound == buddy::Sound::Purr ||
                    heard.sound == buddy::Sound::Munch))
        {
            continue;
        }
        m_voice.play(m_kind, heard, static_cast<float>(m_settings.volume) / 100.0F);
    }
}

void BuddyWindow::tick()
{
    const auto hwnd = static_cast<HWND>(m_window);
    const auto now = std::chrono::steady_clock::now();
    const float passed = std::chrono::duration<float>(now - m_last).count();
    m_framed = false;
    const auto again = [&] {
        m_framed = true;
        KillTimer(hwnd, kTick);
        if (auto* loop = Win32Platform::current())
        {
            loop->nextFrame(this, [this] { tick(); });
        }
    };
    // A screen of 240 Hz shows its steps no better than one of 75, and costs three times as much. But where
    // the hand is, it is, with every picture.
    if (passed < 0.0125F && !m_away)
    {
        if (m_mind.isPointer() && m_shown)
        {
            put();
        }
        again();
        return;
    }
    m_last = now;
    if (now - m_looked > 600ms || m_away)
    {
        m_looked = now;
        if (!m_dot.there())
        {
            m_dotZoom = 0.0F;
        }
        POINT at{};
        // (Not ours to ask: the lock screen or a question of Windows' is in front, and wants the arrow.)
        const bool elsewhere = GetCursorPos(&at) == FALSE;
        const bool away = elsewhere || fullscreenOn(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST));
        if (away != m_away)
        {
            m_away = away;
            if (!away)
            {
                m_mind.come(static_cast<float>(at.x) / m_zoom, static_cast<float>(at.y) / m_zoom);
            }
        }
    }
    if (m_away || m_unread)
    {
        leave();
        return;
    }
    look();
    point();
    if (now - m_waited > 60ms)
    {
        m_waited = now;
        const PointerNow is = pointerNow();
        m_mind.busy(is.waits);
        m_mind.point(is.ours);
        m_pointerSeen = m_pointerSeen || is.shows;
        m_pointerHidden = m_settings.pointer && m_pointerSeen && is.known && !is.shows;
    }
    m_mind.step(passed);
    if (m_model)
    {
        m_life.step(*m_model, {m_mind.pose(), m_mind.x(), m_mind.y(), m_mind.up(), m_mind.asleep()}, passed);
    }
    speak();
    draw();
    const int pace = m_mind.pace();
    if (pace >= 60)
    {
        again();
        return;
    }
    SetTimer(hwnd, kTick, static_cast<UINT>(1000 / pace), nullptr);
}

void BuddyWindow::bringModel()
{
    m_reader = {}; // (one that is being read is waited for: a moment)
    m_model.reset();
    m_unread = false;
    m_life = {};
    if (m_settings.kind != domain::kOwnBuddy)
    {
        return;
    }
    m_reader = std::jthread([self = std::weak_ptr<BuddyWindow*>(m_self), name = m_settings.model,
                             file = m_companions / utf8To16Lossy(m_settings.model)] {
        auto read = readModel(file);
        if (!read)
        {
            log::warn("buddy: {}: {}", name, read.error().toString());
            slint::invoke_from_event_loop([self, name] {
                const auto alive = self.lock();
                if (alive && (*alive)->m_settings.model == name)
                {
                    (*alive)->m_unread = true;
                    (*alive)->leave();
                }
            });
            return;
        }
        slint::invoke_from_event_loop([self, name, model = std::move(*read)] {
            const auto alive = self.lock();
            if (alive && (*alive)->m_settings.model == name)
            {
                (*alive)->m_model = model;
                (*alive)->wake();
            }
        });
    });
}

void BuddyWindow::draw()
{
    const auto hwnd = static_cast<HWND>(m_window);
    buddy::Look look;
    look.kind = m_kind;
    look.coat = m_settings.coat;
    look.scarf = m_scarf;
    look.wearsScarf = m_settings.scarf;
    if (m_settings.kind != domain::kOwnBuddy)
    {
        buddy::draw(look, m_mind.pose(), m_mind.marks(), m_zoom, m_picture);
    }
    else if (m_model)
    {
        m_painter.draw(*m_model, m_life.state(), fitOf(m_settings), m_zoom, m_picture);
        buddy::drawAround(look, m_mind.pose(), m_mind.marks(), m_zoom, m_picture);
    }
    else
    {
        return; // it is being read
    }
    if (m_picture.bgra.empty())
    {
        return;
    }
    if (m_dc == nullptr || m_picture.width != m_width || m_picture.height != m_height)
    {
        release();
        BITMAPINFO bitmap{};
        bitmap.bmiHeader.biSize = sizeof(bitmap.bmiHeader);
        bitmap.bmiHeader.biWidth = m_picture.width;
        bitmap.bmiHeader.biHeight = -m_picture.height; // top-down
        bitmap.bmiHeader.biPlanes = 1;
        bitmap.bmiHeader.biBitCount = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP section = CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, &m_bits, nullptr, 0);
        if (dc == nullptr || section == nullptr)
        {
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
        m_width = m_picture.width;
        m_height = m_picture.height;
    }
    std::memcpy(m_bits, m_picture.bgra.data(), m_picture.bgra.size() * sizeof(std::uint32_t));
    const auto [left, top] = place();
    POINT position{left, top};
    SIZE extent{m_width, m_height};
    POINT origin{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd, nullptr, &position, &extent, static_cast<HDC>(m_dc), &origin, 0, &blend,
                        ULW_ALPHA);
    if (m_pointerHidden)
    {
        if (std::exchange(m_shown, false))
        {
            ShowWindow(hwnd, SW_HIDE); // with the pointer it is
        }
        return;
    }
    if (!std::exchange(m_shown, true))
    {
        platform::placeOver(m_window, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

std::pair<long, long> BuddyWindow::place() const noexcept
{
    return {static_cast<LONG>(std::lround((m_mind.x() - buddy::kFeetX) * m_zoom)),
            static_cast<LONG>(std::lround((m_mind.y() - buddy::kFeetY) * m_zoom))};
}

void BuddyWindow::put()
{
    POINT at{};
    if (GetCursorPos(&at) == FALSE || (at.x == m_drawnX && at.y == m_drawnY))
    {
        return;
    }
    const auto [left, top] = place();
    POINT position{left + at.x - m_drawnX, top + at.y - m_drawnY};
    UpdateLayeredWindow(static_cast<HWND>(m_window), nullptr, &position, nullptr, nullptr, nullptr, 0,
                        nullptr, 0);
}

void BuddyWindow::release() noexcept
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
}

std::intptr_t BuddyWindow::handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam)
{
    const auto hwnd = static_cast<HWND>(m_window);
    switch (message)
    {
    case WM_TIMER:
        if (wParam == kTick)
        {
            tick();
            return 0;
        }
        break;
    case WM_DISPLAYCHANGE:
        m_monitor = nullptr;
        wake();
        break;
    case WM_SETTINGCHANGE:
        if (wParam == SPI_SETCURSORS)
        {
            m_dotZoom = 0.0F; // another look's pointers were put on over the dot
            point();
        }
        break;
    case WM_NCHITTEST:
        return HTTRANSPARENT;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace rmw::barapp
