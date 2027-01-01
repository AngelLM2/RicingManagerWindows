#include "rmw/providers/Clipboard.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"

#include <windows.h>

#include <array>
#include <cstring>
#include <future>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace rmw::providers
{

struct ClipboardWatcher::Shared
{
    std::function<void(std::string)> copied;
    std::mutex mutex;
    std::optional<std::string> toPut;
    HWND window = nullptr;
    std::thread thread;
    int tries = 0; // another program held the clipboard
};

namespace
{

using Shared = ClipboardWatcher::Shared;

constexpr const wchar_t* kClass = L"RicingManagerWindows.ClipboardWatcher";
constexpr UINT kPut = WM_APP + 1;
constexpr UINT_PTR kAgain = 1;
constexpr UINT kAgainMs = 70;
constexpr int kMostTries = 8;

class Opened
{
public:
    explicit Opened(HWND window)
        : m_open(OpenClipboard(window) != FALSE)
    {
    }
    ~Opened()
    {
        if (m_open)
        {
            CloseClipboard();
        }
    }
    Opened(const Opened&) = delete;
    Opened& operator=(const Opened&) = delete;
    Opened(Opened&&) = delete;
    Opened& operator=(Opened&&) = delete;
    explicit operator bool() const noexcept { return m_open; }

private:
    bool m_open;
};

// The clipboard is open: whether what is in it asked not to be kept.
bool secret()
{
    for (const wchar_t* const name : {L"ExcludeClipboardContentFromMonitorProcessing", L"Clipboard Viewer Ignore"})
    {
        if (IsClipboardFormatAvailable(RegisterClipboardFormatW(name)) != FALSE)
        {
            return true;
        }
    }
    const UINT history = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    if (IsClipboardFormatAvailable(history) == FALSE)
    {
        return false;
    }
    // A DWORD, 0: no. One that does not read is taken for a no.
    HANDLE const data = GetClipboardData(history);
    if (data == nullptr || GlobalSize(data) < sizeof(DWORD))
    {
        return true;
    }
    DWORD allowed = 0;
    if (const void* const bytes = GlobalLock(data))
    {
        std::memcpy(&allowed, bytes, sizeof(allowed));
        GlobalUnlock(data);
    }
    return allowed == 0;
}

std::string textThere()
{
    HANDLE const data = GetClipboardData(CF_UNICODETEXT);
    if (data == nullptr)
    {
        return {};
    }
    std::string text;
    const std::size_t most = GlobalSize(data) / sizeof(wchar_t);
    if (const auto* const wide = static_cast<const wchar_t*>(GlobalLock(data)))
    {
        const std::size_t length = wcsnlen(wide, most);
        if (length <= kClipboardTextMaxBytes)
        {
            text = utf16To8Lossy(std::wstring_view(wide, length));
        }
        GlobalUnlock(data);
    }
    return text.size() <= kClipboardTextMaxBytes ? text : std::string();
}

// False: somebody else has it open now.
bool read(Shared& shared, HWND window)
{
    std::string text;
    {
        const Opened clipboard(window);
        if (!clipboard)
        {
            return false;
        }
        if (IsClipboardFormatAvailable(CF_UNICODETEXT) != FALSE && !secret())
        {
            text = textThere();
        }
    }
    if (!text.empty())
    {
        shared.copied(std::move(text));
    }
    return true;
}

bool write(HWND window, std::string_view text)
{
    const std::wstring wide = utf8To16Lossy(text);
    const std::size_t bytes = (wide.size() + 1) * sizeof(wchar_t);
    const Opened clipboard(window);
    if (!clipboard)
    {
        return false;
    }
    HGLOBAL const data = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (data == nullptr)
    {
        return true;
    }
    if (void* const to = GlobalLock(data))
    {
        std::memcpy(to, wide.c_str(), bytes);
        GlobalUnlock(data);
    }
    EmptyClipboard();
    if (SetClipboardData(CF_UNICODETEXT, data) == nullptr)
    {
        GlobalFree(data); // not taken: still ours
        log::warn("clipboard: a text was not taken ({})", GetLastError());
    }
    return true;
}

void attempt(Shared& shared, HWND window)
{
    bool done = false;
    std::optional<std::string> toPut;
    {
        const std::scoped_lock lock(shared.mutex);
        toPut = shared.toPut;
    }
    if (toPut)
    {
        done = write(window, *toPut);
        if (done)
        {
            const std::scoped_lock lock(shared.mutex);
            shared.toPut.reset(); // (the clipboard tells of it in a moment)
        }
    }
    else
    {
        done = read(shared, window);
    }
    if (done || ++shared.tries >= kMostTries)
    {
        KillTimer(window, kAgain);
        shared.tries = 0;
        const std::scoped_lock lock(shared.mutex);
        shared.toPut.reset();
        return;
    }
    SetTimer(window, kAgain, kAgainMs, nullptr);
}

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto* const shared = reinterpret_cast<Shared*>(GetWindowLongPtrW(window, GWLP_USERDATA)); // NOLINT
    switch (message)
    {
    case WM_CLIPBOARDUPDATE:
    case WM_TIMER:
    case kPut:
        if (shared != nullptr)
        {
            attempt(*shared, window);
        }
        return 0;
    case WM_CLOSE:
        RemoveClipboardFormatListener(window);
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, wParam, lParam);
    }
}

void listen(Shared& shared, std::promise<HWND>& ready)
{
    WNDCLASSEXW kind{};
    kind.cbSize = sizeof(kind);
    kind.lpfnWndProc = procedure;
    kind.hInstance = GetModuleHandleW(nullptr);
    kind.lpszClassName = kClass;
    RegisterClassExW(&kind); // (there already, the second time)
    HWND const window =
        CreateWindowExW(0, kClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, kind.hInstance, nullptr);
    if (window != nullptr)
    {
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&shared));
        if (AddClipboardFormatListener(window) == FALSE)
        {
            log::warn("clipboard: cannot listen ({})", GetLastError());
        }
    }
    ready.set_value(window);
    if (window == nullptr)
    {
        log::warn("clipboard: no window ({})", GetLastError());
        return;
    }
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
    {
        DispatchMessageW(&message);
    }
}

} // namespace

ClipboardWatcher::ClipboardWatcher(std::function<void(std::string)> copied)
    : m_shared(std::make_shared<Shared>())
{
    m_shared->copied = std::move(copied);
    std::promise<HWND> ready;
    auto window = ready.get_future();
    m_shared->thread = std::thread([shared = m_shared.get(), &ready] { listen(*shared, ready); });
    m_shared->window = window.get();
}

ClipboardWatcher::~ClipboardWatcher()
{
    if (m_shared->window != nullptr)
    {
        PostMessageW(m_shared->window, WM_CLOSE, 0, 0);
    }
    m_shared->thread.join();
}

void ClipboardWatcher::put(std::string text)
{
    {
        const std::scoped_lock lock(m_shared->mutex);
        m_shared->toPut = std::move(text);
    }
    if (m_shared->window != nullptr)
    {
        PostMessageW(m_shared->window, kPut, 0, 0);
    }
}

} // namespace rmw::providers
