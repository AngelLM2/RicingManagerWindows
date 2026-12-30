#include "WindowList.hpp"

#include "AppLook.hpp"
#include "Tooltip.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/providers/Windows.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;
using namespace std::chrono_literals;

constexpr int kIconSize = 32;       // a window's own icon, for an app the Shell has none for
constexpr int kPluginIconSize = 48; // sharp up to 200%
constexpr auto kSettle = 60ms;      // events come in bursts: look once they stop
constexpr UINT kIconTimeoutMs = 50;
// Asking windows for their icons costs up to 3 x 50 ms each: at most this much per pass (the UI
// thread's heartbeat is watched), the rest on the next pass.
constexpr auto kIconBudget = 250ms;

std::atomic<WindowTracker*> g_tracker{nullptr}; // WinEvent callbacks carry no context

HICON iconHandle(HWND window)
{
    for (const WPARAM kind : {ICON_SMALL2, ICON_SMALL, ICON_BIG})
    {
        DWORD_PTR result = 0;
        // A hung window must not hang the bar.
        if (SendMessageTimeoutW(window, WM_GETICON, kind, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, kIconTimeoutMs,
                                &result) != 0 &&
            result != 0)
        {
            return reinterpret_cast<HICON>(result); // NOLINT(performance-no-int-to-ptr): WM_GETICON
        }
    }
    if (const ULONG_PTR classIcon = GetClassLongPtrW(window, GCLP_HICONSM); classIcon != 0)
    {
        return reinterpret_cast<HICON>(classIcon); // NOLINT(performance-no-int-to-ptr): class icon
    }
    return reinterpret_cast<HICON>(GetClassLongPtrW(window, GCLP_HICON)); // NOLINT(performance-no-int-to-ptr)
}

providers::IconPixels windowIcon(HWND window)
{
    return providers::iconPixels(iconHandle(window), kIconSize);
}

class WindowListProvider final : public Provider
{
public:
    WindowListProvider(const bar::Slot& slot, const Instance& instance)
        : m_property(slot.prefix + "-windows")
        , m_instance(instance)
        , m_tracker(&WindowTracker::instance())
        , m_color(settingString(*slot.item, "icons", "line") == "color")
    {
        instance->set_property(slot.prefix + "-labels", Value(settingBool(*slot.item, "labels", true)));
        instance->set_callback(slot.prefix + "-activate", [this](std::span<const Value> arguments) {
            if (!arguments.empty())
            {
                if (const auto number = arguments[0].to_number();
                    number && *number >= 0 && *number < static_cast<double>(m_shown.size()))
                {
                    Tooltip::instance().hide();
                    WindowTracker::activate(m_shown[static_cast<std::size_t>(*number)]);
                }
            }
            return Value();
        });
        instance->set_callback(slot.prefix + "-hover", [this](std::span<const Value> arguments) {
            const auto number = arguments.size() == 2 ? arguments[0].to_number() : std::nullopt;
            const bool over = arguments.size() == 2 && arguments[1].to_bool().value_or(false);
            if (over && number && *number >= 0 && *number < static_cast<double>(m_shown.size()))
            {
                m_hovered = m_shown[static_cast<std::size_t>(*number)];
                Tooltip::instance().rest([this] { return titleOf(m_hovered); });
            }
            else if (!over)
            {
                Tooltip::instance().hide();
            }
            return Value();
        });
        m_subscription = m_tracker->subscribe([this] { update(); });
        update();
    }

    ~WindowListProvider() override
    {
        Tooltip::instance().hide();
        m_tracker->unsubscribe(m_subscription);
    }
    WindowListProvider(const WindowListProvider&) = delete;
    WindowListProvider& operator=(const WindowListProvider&) = delete;
    WindowListProvider(WindowListProvider&&) = delete;
    WindowListProvider& operator=(WindowListProvider&&) = delete;

private:
    [[nodiscard]] std::string titleOf(void* window) const
    {
        const auto& windows = m_tracker->windows();
        const auto entry = std::ranges::find(windows, window, &WindowTracker::Entry::window);
        return entry != windows.end() ? entry->title : std::string();
    }

    void update()
    {
        std::vector<void*> next;
        std::vector<Value> rows;
        const auto shown = m_instance.lock();
        const int side = shown ? AppFaces::sideIn(*shown) : 0;
        for (const auto& entry : m_tracker->windows())
        {
            const auto id = static_cast<double>(next.size());
            next.push_back(entry.window);
            slint::interpreter::Struct item{
                {"id", Value(id)},
                {"active", Value(entry.window == m_tracker->foreground())},
            };
            AppFaces::show(item, entry.face, m_color, side);
            rows.emplace_back(item);
        }
        const bool fresh = m_model == nullptr;
        if (fresh)
        {
            m_model = std::make_shared<slint::VectorModel<Value>>();
        }
        syncRows(*m_model, m_shown, std::move(next), rows);
        if (auto instance = m_instance.lock(); instance && fresh)
        {
            (*instance)->set_property(m_property, Value(std::shared_ptr<slint::Model<Value>>(m_model)));
        }
    }

    std::string m_property;
    slint::ComponentWeakHandle<slint::interpreter::ComponentInstance> m_instance;
    WindowTracker* m_tracker;
    bool m_color = false; // the apps' own icons
    void* m_hovered = nullptr;
    std::size_t m_subscription = 0;
    std::shared_ptr<slint::VectorModel<Value>> m_model; // one for good: its rows change in place
    std::vector<void*> m_shown;                         // index in the model -> HWND
};

} // namespace

struct WindowTracker::Access
{
    static void changed()
    {
        if (auto* tracker = g_tracker.load())
        {
            tracker->schedule();
        }
    }
};

WindowTracker& WindowTracker::instance()
{
    static WindowTracker tracker;
    return tracker;
}

WindowTracker::WindowTracker()
{
    g_tracker = this;
    m_hooks = std::make_unique<providers::WindowEventHooks>(&Access::changed);
    refresh();
}

WindowTracker::~WindowTracker()
{
    m_hooks.reset();
    g_tracker = nullptr;
}

std::size_t WindowTracker::subscribe(std::function<void()> changed)
{
    const std::size_t id = m_nextSubscriber++;
    m_subscribers.emplace(id, std::move(changed));
    return id;
}

void WindowTracker::unsubscribe(std::size_t id)
{
    m_subscribers.erase(id);
}

void WindowTracker::schedule()
{
    if (m_scheduled)
    {
        return;
    }
    m_scheduled = true;
    slint::Timer::single_shot(kSettle, [this] {
        m_scheduled = false;
        refresh();
    });
}

void WindowTracker::forgetIcons()
{
    AppFaces::instance().forget();
    for (auto& entry : m_windows)
    {
        entry.iconLoaded = false;
    }
    schedule(); // drawn again a few at a time, like new windows
}

AppFace WindowTracker::faceFor(void* window, bool& fromApp)
{
    AppFace face = AppFaces::instance().of(providers::appIdentity(window), window);
    fromApp = !face.line.empty() || (face.picture && !face.picture->empty());
    if (!fromApp)
    {
        face.picture = std::make_shared<AppPicture>(windowIcon(static_cast<HWND>(window)));
    }
    return face;
}

slint::Image WindowTracker::iconOf(const Entry& entry)
{
    if (entry.face.picture && !entry.face.picture->empty())
    {
        return entry.face.picture->at(kPluginIconSize, false);
    }
    return imageFromPixels(windowIcon(static_cast<HWND>(entry.window)));
}

void WindowTracker::refresh()
{
    const std::vector<void*> current = providers::taskbarWindows();

    bool changed = false;
    std::vector<Entry> next;
    next.reserve(current.size());
    for (auto& entry : m_windows)
    {
        if (std::ranges::find(current, entry.window) == current.end())
        {
            changed = true; // closed, hidden, or moved to another desktop
            continue;
        }
        if (std::string title = providers::windowTitle(entry.window); title != entry.title)
        {
            entry.title = std::move(title);
            // A window's own icon may change with its title (some apps show what they hold); the app's
            // does not (a browser's title changes all the time).
            entry.iconLoaded = entry.iconLoaded && entry.appIcon;
            changed = true;
        }
        next.push_back(std::move(entry));
    }
    // New windows after the known ones, the oldest (lowest in the z-order) first.
    for (auto it = current.rbegin(); it != current.rend(); ++it)
    {
        if (std::ranges::none_of(next, [&](const Entry& entry) { return entry.window == *it; }))
        {
            // Until its app's name and icon are asked for (just below, or on the next pass).
            Entry entry{.window = *it, .title = providers::windowTitle(*it)};
            entry.face.name = tidyAppName(providers::windowApp(*it));
            next.push_back(std::move(entry));
            changed = true;
        }
    }
    const auto started = std::chrono::steady_clock::now();
    bool iconsLeft = false;
    for (auto& entry : next)
    {
        if (entry.iconLoaded)
        {
            continue;
        }
        if (std::chrono::steady_clock::now() - started > kIconBudget)
        {
            iconsLeft = true;
            continue;
        }
        entry.face = faceFor(entry.window, entry.appIcon);
        entry.iconLoaded = true;
        changed = true;
    }
    if (iconsLeft)
    {
        schedule();
    }
    void* foreground = GetForegroundWindow();
    changed = changed || foreground != m_foreground;
    m_windows = std::move(next);
    m_foreground = foreground;
    if (!changed)
    {
        return;
    }
    const auto subscribers = m_subscribers; // a callback may unsubscribe
    for (const auto& [id, callback] : subscribers)
    {
        callback();
    }
}

void WindowTracker::activate(void* handle)
{
    providers::activateWindow(handle);
}

std::unique_ptr<Provider> makeWindowListProvider(const bar::Slot& slot, const Instance& instance)
{
    return std::make_unique<WindowListProvider>(slot, instance);
}

} // namespace rmw::barapp
