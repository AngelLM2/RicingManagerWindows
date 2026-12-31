#include "AppFaces.hpp"

#include "AppLook.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Apps.hpp"

#include <windows.h>

#include <objbase.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <system_error>
#include <thread>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr std::size_t kFacesKept = 256;
constexpr UINT kIconTimeoutMs = 80;

// A console of its own (not a tab in Terminal): programs that have no icon mostly are one.
bool isConsole(void* window)
{
    std::array<wchar_t, 32> name{};
    return window != nullptr &&
           GetClassNameW(static_cast<HWND>(window), name.data(), static_cast<int>(name.size())) != 0 &&
           std::wstring_view(name.data()) == L"ConsoleWindowClass";
}

// As the bar's root works out bar-size (libs/bar/src/Source.cpp).
double tileOf(const Instance& bar)
{
    const auto thickness = bar->get_property("bar-thickness");
    return std::clamp((thickness ? thickness->to_number().value_or(0.0) : 0.0) - 10.0, 20.0, 40.0);
}

int pixelsIn(const Instance& bar, double length)
{
    return static_cast<int>(std::lround(length * bar->window().scale_factor()));
}

// The icon a window gives itself. A hung window must not hold the others' icons for long.
HICON windowIcon(HWND window)
{
    for (const WPARAM kind : {ICON_BIG, ICON_SMALL2, ICON_SMALL})
    {
        DWORD_PTR result = 0;
        if (SendMessageTimeoutW(window, WM_GETICON, kind, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, kIconTimeoutMs,
                                &result) != 0 &&
            result != 0)
        {
            return reinterpret_cast<HICON>(result); // NOLINT(performance-no-int-to-ptr): WM_GETICON
        }
    }
    for (const int which : {GCLP_HICON, GCLP_HICONSM})
    {
        if (const ULONG_PTR icon = GetClassLongPtrW(window, which); icon != 0)
        {
            return reinterpret_cast<HICON>(icon); // NOLINT(performance-no-int-to-ptr): class icon
        }
    }
    return nullptr;
}

} // namespace

// The thread that asks the Shell, one thing after another, oldest first.
struct AppFaces::Loader : std::enable_shared_from_this<AppFaces::Loader>
{
    struct Question
    {
        std::wstring key;
        std::wstring identity;
        void* window = nullptr;
        int side = 0;
    };

    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Question> questions;
    bool running = false;

    void ask(Question question)
    {
        const std::scoped_lock lock(mutex);
        questions.push_back(std::move(question));
        if (running)
        {
            wake.notify_one();
            return;
        }
        try
        {
            std::thread([self = shared_from_this()] { self->run(); }).detach();
            running = true;
        }
        catch (const std::system_error& e)
        {
            log::warn("bar: no thread to ask for the apps' icons: {}", e.what());
        }
    }

    void run()
    {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        for (;;)
        {
            Question question;
            {
                std::unique_lock lock(mutex);
                // Nothing to ask for a while: the thread goes, and another one comes when it is needed.
                if (!wake.wait_for(lock, std::chrono::seconds(20), [this] { return !questions.empty(); }))
                {
                    running = false;
                    break;
                }
                question = std::move(questions.front());
                questions.pop_front();
            }
            Answer answer{question.key, {}, question.side, {}};
            try
            {
                if (question.side == 0)
                {
                    answer.name = tidyAppName(providers::appName(question.identity, question.window));
                }
                else
                {
                    answer.pixels = providers::fitPixels(
                        providers::appIconPixels(question.identity, question.side), question.side);
                    if (answer.pixels.empty() && question.window != nullptr)
                    {
                        answer.pixels = providers::fitPixels(
                            providers::iconPixels(windowIcon(static_cast<HWND>(question.window))),
                            question.side);
                    }
                }
            }
            catch (const std::exception& e)
            {
                log::warn("bar: an app's name or icon: {}", e.what());
            }
            slint::invoke_from_event_loop(
                [answer = std::move(answer)]() mutable { AppFaces::instance().answered(std::move(answer)); });
        }
        if (SUCCEEDED(com))
        {
            CoUninitialize();
        }
    }
};

AppPicture::AppPicture(std::wstring key, std::wstring identity, void* window)
    : m_key(std::move(key))
    , m_identity(std::move(identity))
    , m_window(window)
{
}

AppPicture::AppPicture(providers::IconPixels pixels)
{
    m_pixels.emplace(std::max(pixels.width, pixels.height), std::move(pixels));
}

slint::Image AppPicture::at(int side, bool masked)
{
    side = std::max(side, 8);
    const auto key = std::pair(side, masked);
    if (const auto known = m_drawn.find(key); known != m_drawn.end())
    {
        return known->second;
    }
    auto found = m_pixels.find(side);
    if (found == m_pixels.end())
    {
        if (m_identity.empty())
        {
            if (m_pixels.empty() || !m_pixels.begin()->second)
            {
                return {};
            }
            found = m_pixels.emplace(side, providers::fitPixels(*m_pixels.begin()->second, side)).first;
        }
        else
        {
            m_pixels.emplace(side, std::nullopt);
            AppFaces::instance().ask(m_key, m_identity, m_window, side);
            return {};
        }
    }
    if (!found->second || found->second->empty())
    {
        return {};
    }
    return m_drawn.emplace(key, imageFromPixels(masked ? oneColor(*found->second) : *found->second))
        .first->second;
}

bool AppPicture::missing(int side) const
{
    const auto found = m_pixels.find(std::max(side, 8));
    return found != m_pixels.end() && found->second && found->second->empty();
}

AppFaces& AppFaces::instance()
{
    static AppFaces faces;
    return faces;
}

void AppFaces::ask(const std::wstring& key, const std::wstring& identity, void* window, int side)
{
    if (!m_loader)
    {
        m_loader = std::make_shared<Loader>();
    }
    m_loader->ask({key, identity, window, side});
}

void AppFaces::answered(Answer answer)
{
    const auto face = m_faces.find(answer.key);
    if (face == m_faces.end())
    {
        return; // forgotten meanwhile
    }
    if (answer.side == 0)
    {
        if (answer.name.empty() || answer.name == face->second->name)
        {
            return;
        }
        face->second->name = std::move(answer.name);
    }
    else
    {
        face->second->picture->m_pixels[answer.side] = std::move(answer.pixels);
    }
    // Several come together: told once.
    if (!m_telling)
    {
        m_telling = true;
        slint::Timer::single_shot(std::chrono::milliseconds(12), [this] {
            m_telling = false;
            if (m_changed)
            {
                m_changed();
            }
        });
    }
}

std::shared_ptr<const AppFace> AppFaces::of(const std::wstring& identity, void* window)
{
    const std::wstring key = platform::comparableAppId(identity);
    if (const auto known = m_faces.find(key); known != m_faces.end() && !key.empty())
    {
        return known->second;
    }
    auto face = std::make_shared<AppFace>();
    const auto slash = identity.find_last_of(L"\\/");
    const std::string program =
        window != nullptr ? providers::windowApp(window)
                          : utf16To8Lossy(identity.substr(slash == std::wstring::npos ? 0 : slash + 1));
    face->name = tidyAppName(program); // until the Shell says better
    if (key.empty())
    {
        face->picture = std::make_shared<AppPicture>(providers::IconPixels{});
        return face; // nobody knows whose window it is: not kept
    }
    face->given = providers::hasAppIconFile(identity);
    face->picture = std::make_shared<AppPicture>(key, identity, window);
    if (face->given)
    {
        // the rice's word is the last one
    }
    else if (const std::string_view line = lineIconOf(program, identity); !line.empty())
    {
        // The first app with it keeps it, also after its last window closes: icons do not swap.
        if (m_lines.emplace(line, key).first->second == key)
        {
            face->line = line;
        }
    }
    else if (isConsole(window))
    {
        face->line = "term"; // each has its name
    }
    if (m_faces.size() >= kFacesKept)
    {
        m_faces.clear();
    }
    m_faces[key] = face;
    ask(key, identity, window, 0);
    return face;
}

void AppFaces::forget()
{
    m_faces.clear();
    m_lines.clear();
}

int AppFaces::sideIn(const Instance& bar)
{
    const double tile = tileOf(bar);
    return pixelsIn(bar, tile * (tile < 26.0 ? 0.78 : 0.66));
}

int AppFaces::coverSideIn(const Instance& bar)
{
    return pixelsIn(bar, tileOf(bar) - 4.0);
}

void AppFaces::show(slint::interpreter::Struct& row, const AppFace& face, bool color, int side)
{
    // Its own icon as it is, one of ours, or its own in one color; the generic window when it has none.
    const bool own = color || face.given;
    const bool masked = !own && face.line.empty();
    slint::Image icon;
    if (own || masked)
    {
        icon = face.picture->at(side, masked);
    }
    const bool none = icon.size().width == 0;
    const std::string_view line = own || masked
                                      ? none && face.picture->missing(side)
                                            ? face.line.empty() ? std::string_view("window") : face.line
                                            : std::string_view()
                                      : face.line;
    row.set_field("name", Value(slint::SharedString(face.name)));
    row.set_field("line", Value(slint::SharedString(line)));
    row.set_field("icon", Value(icon));
    row.set_field("mask", Value(masked && !none));
}

} // namespace rmw::barapp
