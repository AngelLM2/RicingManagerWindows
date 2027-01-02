#include "PetWindow.hpp"

#include "MenuWindow.hpp"
#include "ScreenWatch.hpp"
#include "SlintPlatform.hpp"
#include "StudyLink.hpp"

#include "rmw/bar/Buddy.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/platform/Veil.hpp"

#include <windows.h>

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

namespace rmw::barapp
{
namespace
{

using namespace std::chrono_literals;

constexpr const wchar_t* kClassName = L"RicingManagerWindows.Pet";
constexpr UINT_PTR kTick = 1;
constexpr UINT kWalkMs = 33;
constexpr UINT kAwayMs = 1000;
constexpr double kDragFrom = 5.0; // logical pixels

} // namespace

struct PetWindow::Access
{
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<PetWindow*>( // NOLINT(performance-no-int-to-ptr)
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
            log::error("pet: window message {}: {}", message, e.what());
            return 0;
        }
    }
};

PetWindow::PetWindow(domain::PetConfig pet, Host host)
    : m_pet(std::move(pet))
    , m_host(std::move(host))
    , m_mind(static_cast<std::uint32_t>(GetTickCount64()))
    , m_last(std::chrono::steady_clock::now())
{
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &Access::proc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_HAND);
    windowClass.lpszClassName = kClassName;
    RegisterClassExW(&windowClass); // fails harmlessly when it already exists
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE,
                                kClassName, L"Mira pet", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (hwnd == nullptr)
    {
        log::error("pet: CreateWindowEx failed ({})", GetLastError());
        return;
    }
    m_window = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    log::info("pet: a {} came",
              m_pet.kind == "cat" && !m_pet.coat.empty() ? m_pet.coat + " cat" : m_pet.kind);
    wake();
}

PetWindow::~PetWindow()
{
    if (auto* loop = Win32Platform::current())
    {
        loop->cancelFrame(this);
    }
    release();
    if (m_window != nullptr)
    {
        SetWindowLongPtrW(static_cast<HWND>(m_window), GWLP_USERDATA, 0);
        DestroyWindow(static_cast<HWND>(m_window));
    }
}

void PetWindow::wear(const domain::PetConfig& pet)
{
    m_pet = pet;
    m_mind.love(); // look at me
    wake();
}

void PetWindow::nap()
{
    m_mind.nap();
    wake();
}

void PetWindow::wake()
{
    if (m_window != nullptr)
    {
        SetTimer(static_cast<HWND>(m_window), kTick, USER_TIMER_MINIMUM, nullptr);
    }
}

bar::Rect PetWindow::standingAt(double floor) const
{
    const auto px = [](double at) { return static_cast<std::int32_t>(std::lround(at)); };
    const double half = kPetWide / 2.0 * m_ground.scale;
    return {px(m_mind.x() - half), px(floor - (kPetTall * m_ground.scale)), px(m_mind.x() + half), px(floor)};
}

bool PetWindow::climb()
{
    const bool wasOn = std::exchange(m_onMenu, false);
    if (!m_shown && !wasOn && m_drawn.empty())
    {
        return true; // it has not come yet
    }
    if (m_mind.look().doing == PetDoing::Held)
    {
        return true;
    }
    PetMind::Ledge& ledge = m_ground.ledge;
    const bar::Rect here = standingAt(ledge.floor);
    const auto panel = MenuWindow::panelOver(here);
    if (!panel)
    {
        // One beside it: it walks up to that, not behind it.
        const bar::Rect along{static_cast<std::int32_t>(ledge.left), here.top,
                              static_cast<std::int32_t>(ledge.right), here.bottom};
        if (const auto beside = MenuWindow::panelOver(along))
        {
            const double apart = 2.0 * m_ground.scale;
            if (beside->left >= here.right)
            {
                ledge.right = std::min(ledge.right, beside->left - apart);
            }
            else
            {
                ledge.left = std::max(ledge.left, beside->right + apart);
            }
        }
        return true;
    }
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(static_cast<HMONITOR>(m_ground.monitor), &info) != FALSE &&
        standingAt(panel->top).top < info.rcMonitor.top)
    {
        return false;
    }
    // Only over its own ground: it comes down where it went up.
    const double corner = 14.0 * m_ground.scale;
    ledge.left = std::max(ledge.left, panel->left + corner);
    ledge.right = std::min(ledge.right, panel->right - corner);
    if (ledge.left > ledge.right)
    {
        ledge.left = ledge.right = (ledge.left + ledge.right) / 2.0;
    }
    ledge.floor = panel->top;
    // Behind the menu on the way, then in front of its shadow.
    m_onMenu = m_mind.y() <= ledge.floor + 1.0;
    if (m_onMenu && !wasOn)
    {
        platform::placeOver(m_window, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
    return true;
}

void PetWindow::tick()
{
    const auto now = std::chrono::steady_clock::now();
    const double passed = std::chrono::duration<double>(now - std::exchange(m_last, now)).count();
    const auto hwnd = static_cast<HWND>(m_window);
    m_ground = m_host.ground();
    m_ground.scale *= petTimes(m_pet.size); // all of it, as on a screen of larger pixels
    if (now - m_looked > 1s)
    {
        m_looked = now;
        m_away = fullscreenOn(m_ground.monitor);
    }
    if (m_away || m_ground.ledge.right <= m_ground.ledge.left || !climb())
    {
        if (std::exchange(m_shown, false))
        {
            ShowWindow(hwnd, SW_HIDE);
        }
        SetTimer(hwnd, kTick, kAwayMs, nullptr);
        return;
    }
    m_mind.setLedge(m_ground.ledge, m_ground.scale);
    m_mind.step(passed);
    draw();
    if (m_mind.moving())
    {
        KillTimer(hwnd, kTick);
        if (auto* loop = Win32Platform::current())
        {
            loop->nextFrame(this, [this] { tick(); });
        }
        return;
    }
    const PetDoing doing = m_mind.look().doing;
    SetTimer(hwnd, kTick,
             doing == PetDoing::Walk || doing == PetDoing::Loved
                 ? kWalkMs
                 : static_cast<UINT>(std::lround(petRests(m_pet, m_mind.look()) * 1000.0)),
             nullptr);
}

void PetWindow::draw()
{
    PetLook look = m_mind.look();
    look.stage = bar::buddy::stageOf(StudyLink::instance().all());
    if (m_pet.kind == "eyes" || (m_pet.kind != "mini" && look.doing == PetDoing::Sit))
    {
        POINT mouse{};
        GetCursorPos(&mouse);
        const double dx = mouse.x - m_mind.x();
        const double dy = mouse.y - (m_mind.y() - (18.0 * m_ground.scale));
        const double away = std::hypot(dx, dy) + (90.0 * m_ground.scale);
        // In steps too small to see: an unmoved picture is not drawn again.
        look.lookX = std::round(dx / away * 24.0) / 24.0;
        look.lookY = std::round(dy / away * 24.0) / 24.0;
    }
    providers::IconPixels picture = drawPet(m_pet, look, m_ground.scale);
    const auto left = static_cast<std::int32_t>(std::lround(m_mind.x() - (picture.width / 2.0)));
    const auto top = static_cast<std::int32_t>(std::lround(m_mind.y() - picture.height));
    const auto hwnd = static_cast<HWND>(m_window);
    const bool same = m_dc != nullptr && picture.width == m_drawn.width && picture.height == m_drawn.height &&
                      picture.rgba == m_drawn.rgba;
    if (!same)
    {
        if (m_dc == nullptr || picture.width != m_width || picture.height != m_height)
        {
            release();
            BITMAPINFO bitmap{};
            bitmap.bmiHeader.biSize = sizeof(bitmap.bmiHeader);
            bitmap.bmiHeader.biWidth = picture.width;
            bitmap.bmiHeader.biHeight = -picture.height; // top-down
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
            m_width = picture.width;
            m_height = picture.height;
        }
        const std::span bits(static_cast<std::uint32_t*>(m_bits),
                             static_cast<std::size_t>(picture.width) *
                                 static_cast<std::size_t>(picture.height));
        for (std::size_t i = 0; i < bits.size(); ++i)
        {
            const std::uint32_t alpha = picture.rgba[(i * 4) + 3];
            const auto times = [&](std::size_t channel) {
                return ((picture.rgba[(i * 4) + channel] * alpha) + 127U) / 255U;
            };
            bits[i] = (alpha << 24U) | (times(0) << 16U) | (times(1) << 8U) | times(2);
        }
        m_drawn = std::move(picture);
        POINT position{left, top};
        SIZE extent{m_width, m_height};
        POINT origin{0, 0};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(hwnd, nullptr, &position, &extent, static_cast<HDC>(m_dc), &origin, 0, &blend,
                            ULW_ALPHA);
    }
    else if (left != m_left || top != m_top)
    {
        SetWindowPos(hwnd, nullptr, left, top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    m_left = left;
    m_top = top;
    if (!std::exchange(m_shown, true))
    {
        platform::placeOver(m_window, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

void PetWindow::release() noexcept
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

std::intptr_t PetWindow::handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam)
{
    const auto hwnd = static_cast<HWND>(m_window);
    const auto onScreen = [&] {
        POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ClientToScreen(hwnd, &at);
        return at;
    };
    const auto letGo = [&] {
        // As fast as the mouse went in the last tenth of a second.
        double speedX = 0.0;
        double speedY = 0.0;
        if (m_trace.size() >= 2)
        {
            const double span = std::chrono::duration<double>(m_trace.back().at - m_trace.front().at).count();
            if (span > 0.01 && std::chrono::steady_clock::now() - m_trace.back().at < 80ms)
            {
                speedX = (m_trace.back().x - m_trace.front().x) / span;
                speedY = (m_trace.back().y - m_trace.front().y) / span;
            }
        }
        m_trace.clear();
        m_mind.letGo(speedX, speedY);
        wake();
    };
    switch (message)
    {
    case WM_TIMER:
        if (wParam == kTick)
        {
            tick();
            return 0;
        }
        break;
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_LBUTTONDOWN: {
        const POINT at = onScreen();
        MenuWindow::pressed(at.x, at.y);
        m_pressed = true;
        m_dragged = false;
        m_pressX = at.x;
        m_pressY = at.y;
        m_gripX = m_mind.x() - at.x;
        m_gripY = m_mind.y() - at.y;
        SetCapture(hwnd);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!m_pressed)
        {
            return 0;
        }
        const POINT at = onScreen();
        if (!m_dragged)
        {
            if (std::hypot(at.x - m_pressX, at.y - m_pressY) < kDragFrom * m_ground.scale)
            {
                return 0;
            }
            m_dragged = true;
            m_mind.grab();
        }
        const auto now = std::chrono::steady_clock::now();
        m_trace.push_back({now, at.x, at.y});
        while (now - m_trace.front().at > 100ms)
        {
            m_trace.pop_front();
        }
        m_mind.carry(at.x + m_gripX, at.y + m_gripY);
        wake();
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
        if (!std::exchange(m_pressed, false))
        {
            return 0;
        }
        if (message == WM_LBUTTONUP)
        {
            ReleaseCapture();
        }
        if (std::exchange(m_dragged, false))
        {
            letGo();
        }
        else if (message == WM_LBUTTONUP)
        {
            m_mind.love();
            wake();
        }
        return 0;
    case WM_RBUTTONUP:
        if (m_host.menu)
        {
            m_host.menu();
        }
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace rmw::barapp
