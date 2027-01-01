#include "MouseEar.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <utility>

namespace rmw::barapp
{
namespace
{

constexpr const wchar_t* kClassName = L"RicingManagerWindows.MouseEar";

struct Listener
{
    std::function<void(const MouseNews&)> heard;
    bool moves = false;
};

// UI thread only.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
std::map<std::size_t, Listener> g_listeners;
std::size_t g_next = 1;
HWND g_window = nullptr;
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

MouseNews newsOf(const RAWMOUSE& mouse) noexcept
{
    using Button = MouseNews::Button;
    constexpr std::array<std::pair<USHORT, Button>, 5> kDown = {
        {{RI_MOUSE_LEFT_BUTTON_DOWN, Button::Left},
         {RI_MOUSE_RIGHT_BUTTON_DOWN, Button::Right},
         {RI_MOUSE_MIDDLE_BUTTON_DOWN, Button::Middle},
         {RI_MOUSE_BUTTON_4_DOWN, Button::Other},
         {RI_MOUSE_BUTTON_5_DOWN, Button::Other}}};
    constexpr std::array<std::pair<USHORT, Button>, 3> kUp = {{{RI_MOUSE_LEFT_BUTTON_UP, Button::Left},
                                                               {RI_MOUSE_RIGHT_BUTTON_UP, Button::Right},
                                                               {RI_MOUSE_MIDDLE_BUTTON_UP, Button::Middle}}};
    MouseNews news;
    for (const auto& [flag, button] : kDown)
    {
        news.pressed = (mouse.usButtonFlags & flag) != 0 ? button : news.pressed;
    }
    for (const auto& [flag, button] : kUp)
    {
        news.released = (mouse.usButtonFlags & flag) != 0 ? button : news.released;
    }
    if ((mouse.usButtonFlags & RI_MOUSE_WHEEL) != 0)
    {
        news.wheel =
            static_cast<float>(static_cast<SHORT>(mouse.usButtonData)) / static_cast<float>(WHEEL_DELTA);
    }
    news.moved = mouse.lLastX != 0 || mouse.lLastY != 0 || (mouse.usFlags & MOUSE_MOVE_ABSOLUTE) != 0;
    return news;
}

void tell(const MouseNews& news)
{
    const bool only = news.pressed == MouseNews::Button::None && news.released == MouseNews::Button::None &&
                      news.wheel == 0.0F;
    const auto listeners = g_listeners; // one may leave as it hears
    for (const auto& [id, listener] : listeners)
    {
        if ((!only || (news.moved && listener.moves)) && g_listeners.contains(id))
        {
            listener.heard(news);
        }
    }
}

} // namespace

struct MouseEar::Access
{
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_INPUT)
        {
            try
            {
                hear(reinterpret_cast<HRAWINPUT>(lParam)); // NOLINT(performance-no-int-to-ptr)
            }
            catch (const std::exception& e)
            {
                log::error("mouse: {}", e.what());
            }
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    static void hear(HRAWINPUT input)
    {
        bool moved = false;
        const auto take = [&](const RAWINPUT& raw) {
            if (raw.header.dwType != RIM_TYPEMOUSE)
            {
                return;
            }
            MouseNews news = newsOf(raw.data.mouse);
            moved = moved || news.moved;
            news.moved = false;
            if (news.pressed != MouseNews::Button::None || news.released != MouseNews::Button::None ||
                news.wheel != 0.0F)
            {
                tell(news);
            }
        };
        RAWINPUT raw{};
        UINT size = sizeof(raw);
        if (GetRawInputData(input, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) != static_cast<UINT>(-1))
        {
            take(raw);
        }
        // A fast mouse tells of each hair's breadth, thousands a second: all that wait, at once.
        alignas(8) std::array<std::byte, sizeof(RAWINPUT) * 64> waiting{};
        for (int turn = 0; turn < 8; ++turn)
        {
            UINT room = static_cast<UINT>(waiting.size());
            auto* const first = reinterpret_cast<RAWINPUT*>(waiting.data());
            const UINT count = GetRawInputBuffer(first, &room, sizeof(RAWINPUTHEADER));
            if (count == 0 || count == static_cast<UINT>(-1))
            {
                break;
            }
            const RAWINPUT* one = first;
            for (UINT i = 0; i < count; ++i)
            {
                take(*one);
                const auto next =
                    (reinterpret_cast<std::uintptr_t>(one) + one->header.dwSize + 7U) & ~std::uintptr_t{7};
                one = reinterpret_cast<const RAWINPUT*>(next); // NOLINT(performance-no-int-to-ptr)
            }
        }
        if (moved)
        {
            MouseNews news;
            news.moved = true;
            tell(news);
        }
    }
};

MouseEar& MouseEar::instance()
{
    static MouseEar ear;
    return ear;
}

std::size_t MouseEar::subscribe(std::function<void(const MouseNews&)> heard, bool moves)
{
    const std::size_t id = g_next++;
    g_listeners.emplace(id, Listener{std::move(heard), moves});
    if (g_listeners.size() == 1)
    {
        listen(true);
    }
    return id;
}

void MouseEar::unsubscribe(std::size_t id)
{
    if (g_listeners.erase(id) > 0 && g_listeners.empty())
    {
        listen(false);
    }
}

void MouseEar::listen(bool on)
{
    if (on && g_window == nullptr)
    {
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.lpfnWndProc = &Access::proc;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = kClassName;
        RegisterClassExW(&windowClass); // fails harmlessly when it already exists
        g_window = CreateWindowExW(0, kClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                   GetModuleHandleW(nullptr), nullptr);
    }
    RAWINPUTDEVICE mouse{};
    mouse.usUsagePage = 0x01; // generic desktop
    mouse.usUsage = 0x02;     // mouse
    mouse.dwFlags = on ? RIDEV_INPUTSINK : RIDEV_REMOVE;
    mouse.hwndTarget = on ? g_window : nullptr;
    if (RegisterRawInputDevices(&mouse, 1, sizeof(mouse)) == FALSE)
    {
        log::warn("mouse: it cannot be heard ({})", GetLastError());
    }
    if (!on && g_window != nullptr)
    {
        DestroyWindow(std::exchange(g_window, nullptr));
    }
}

} // namespace rmw::barapp
