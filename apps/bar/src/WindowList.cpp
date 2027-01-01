#include "WindowList.hpp"

#include "BarWindow.hpp"
#include "PopupMenu.hpp"
#include "Tooltip.hpp"
#include "WorkspacesWidget.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/platform/Apps.hpp"
#include "rmw/providers/Windows.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <optional>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;
using namespace std::chrono_literals;

constexpr int kPluginIconSize = 48; // sharp up to 200%
constexpr auto kSettle = 60ms;      // events come in bursts: look once they stop
constexpr auto kSaysWhoItIs = 2s;   // some apps set their id a moment after their window

std::atomic<WindowTracker*> g_tracker{nullptr}; // WinEvent callbacks carry no context

class WindowListProvider final : public Provider
{
public:
    WindowListProvider(const bar::Slot& slot, const Instance& instance)
        : m_prefix(slot.prefix)
        , m_instance(instance)
        , m_tracker(&WindowTracker::instance())
        , m_color(settingString(*slot.item, "icons", "color") != "line")
    {
        instance->set_property(m_prefix + "-labels", Value(settingBool(*slot.item, "labels", true)));
        instance->set_property(m_prefix + "-filled", Value(!m_color));
        const auto on = [&](const char* callback, void (WindowListProvider::*act)(void*)) {
            instance->set_callback(m_prefix + callback, [this, act](std::span<const Value> arguments) {
                if (void* const window = windowAt(arguments))
                {
                    Tooltip::instance().hide();
                    (this->*act)(window);
                }
                return Value();
            });
        };
        on("-activate", &WindowListProvider::activate);
        on("-middle", &WindowListProvider::openAnother);
        on("-context", &WindowListProvider::menu);
        instance->set_callback(m_prefix + "-more", [this](std::span<const Value> arguments) {
            more(firstHidden(arguments, m_shown.size()));
            return Value();
        });
        instance->set_callback(m_prefix + "-hover", [this](std::span<const Value> arguments) {
            const bool over = arguments.size() == 2 && arguments[1].to_bool().value_or(false);
            void* const window = windowAt(arguments);
            if (over && window != nullptr)
            {
                m_hovered = window;
                Tooltip::instance().rest([this] { return titleOf(m_hovered); });
            }
            else if (!over)
            {
                m_hovered = nullptr;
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
        PopupMenu::instance().forget(this);
        m_tracker->unsubscribe(m_subscription);
    }
    WindowListProvider(const WindowListProvider&) = delete;
    WindowListProvider& operator=(const WindowListProvider&) = delete;
    WindowListProvider(WindowListProvider&&) = delete;
    WindowListProvider& operator=(WindowListProvider&&) = delete;

private:
    [[nodiscard]] void* windowAt(std::span<const Value> arguments) const
    {
        const auto number = arguments.empty() ? std::nullopt : arguments[0].to_number();
        return number && *number >= 0 && *number < static_cast<double>(m_shown.size())
                   ? m_shown[static_cast<std::size_t>(*number)]
                   : nullptr;
    }

    [[nodiscard]] std::string titleOf(void* window) const
    {
        const auto* entry = m_tracker->find(window);
        return entry != nullptr ? entry->title : std::string();
    }

    void activate(void* window) { WindowTracker::activate(window); }

    void openAnother(void* window)
    {
        if (const auto* entry = m_tracker->find(window))
        {
            platform::launchAnotherInBackground(entry->identity, "bar: window list");
        }
    }

    void menu(void* window)
    {
        const auto* entry = m_tracker->find(window);
        const auto instance = m_instance.lock();
        if (entry == nullptr || !instance)
        {
            return;
        }
        BarWindow::contextTaken();
        const bool pt = portuguese();
        std::vector<PopupRow> rows = {
            {.label = entry->face->name, .heading = true},
            {.id = "new", .label = pt ? "Abrir outra janela" : "Open another window", .icon = "plus"},
            {.id = "minimize", .label = pt ? "Minimizar" : "Minimize", .icon = "minus"},
            {},
            {.id = "close", .label = pt ? "Fechar janela" : "Close window", .icon = "close", .danger = true}};
        PopupMenu::instance().show(
            *instance, barWindowOf(instance), std::move(rows),
            [this, window](std::string_view id) {
                if (id == "new")
                {
                    openAnother(window);
                }
                else if (id == "minimize")
                {
                    providers::minimizeWindow(window);
                }
                else if (id == "close")
                {
                    providers::closeWindow(window);
                }
            },
            this);
    }

    // The windows the bar has no room for (RmwRoom), by title: one of them comes forward.
    void more(std::size_t from)
    {
        const auto instance = m_instance.lock();
        if (!instance || from >= m_shown.size())
        {
            return;
        }
        Tooltip::instance().hide();
        std::vector<PopupRow> rows;
        std::vector<void*> windows(m_shown.begin() + static_cast<std::ptrdiff_t>(from), m_shown.end());
        for (std::size_t i = 0; i < windows.size(); ++i)
        {
            const auto* entry = m_tracker->find(windows[i]);
            const std::string title = titleOf(windows[i]);
            rows.push_back({.id = std::to_string(i),
                            .label = title.empty() && entry != nullptr ? entry->face->name : title,
                            .icon = "window",
                            .checked = windows[i] == m_tracker->foreground()});
        }
        PopupMenu::instance().show(
            *instance, barWindowOf(instance), std::move(rows),
            [windows = std::move(windows)](std::string_view id) {
                std::size_t which = 0;
                if (std::from_chars(id.data(), id.data() + id.size(), which).ec == std::errc{} &&
                    which < windows.size())
                {
                    providers::focusWindow(windows[which]);
                }
            },
            this);
    }

    void update()
    {
        std::vector<void*> next;
        std::vector<Value> rows;
        const auto shown = m_instance.lock();
        if (!shown)
        {
            return;
        }
        const int side = AppFaces::sideIn(shown);
        int current = -1;
        for (const auto& entry : m_tracker->windows())
        {
            const bool active = entry.window == m_tracker->foreground();
            if (active)
            {
                current = static_cast<int>(next.size());
            }
            slint::interpreter::Struct item{
                {"id", Value(static_cast<double>(next.size()))},
                {"active", Value(active)},
                {"attention", Value(entry.attention)},
            };
            next.push_back(entry.window);
            AppFaces::show(item, *entry.face, m_color, side);
            rows.emplace_back(item);
        }
        const bool fresh = m_model == nullptr;
        if (fresh)
        {
            m_model = std::make_shared<slint::VectorModel<Value>>();
        }
        syncRows(*m_model, m_shown, std::move(next), rows);
        if (fresh)
        {
            shown->set_rows(m_prefix + "-windows", m_model);
        }
        shown->set_property(m_prefix + "-current", Value(static_cast<double>(current)));
        if (m_hovered != nullptr && std::ranges::find(m_shown, m_hovered) == m_shown.end())
        {
            m_hovered = nullptr; // it closed under the mouse: its tip would stay for ever
            Tooltip::instance().hide();
        }
    }

    std::string m_prefix;
    std::weak_ptr<BuiltUi> m_instance;
    WindowTracker* m_tracker;
    bool m_color = true; // the apps' own icons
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
    AppFaces::instance().setOnChanged([this] { tell(); });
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

const WindowTracker::Entry* WindowTracker::find(void* window) const noexcept
{
    const auto entry = std::ranges::find(m_windows, window, &Entry::window);
    return entry != m_windows.end() ? &*entry : nullptr;
}

void WindowTracker::tell()
{
    const auto subscribers = m_subscribers; // a callback may unsubscribe
    for (const auto& [id, callback] : subscribers)
    {
        callback();
    }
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
    refresh(true);
}

void WindowTracker::asksForAttention(void* window)
{
    const auto entry = std::ranges::find(m_windows, window, &Entry::window);
    if (entry == m_windows.end() || entry->attention || entry->window == m_foreground)
    {
        return;
    }
    entry->attention = true;
    tell();
    if (m_onAttention)
    {
        m_onAttention();
    }
}

slint::Image WindowTracker::iconOf(const Entry& entry)
{
    return entry.face->picture->at(kPluginIconSize,
                                   false); // empty at first; subscribers are told when it comes
}

void WindowTracker::refresh(bool facesToo)
{
    const std::vector<void*> current = providers::taskbarWindows();
    const auto now = std::chrono::steady_clock::now();
    bool changed = facesToo;
    bool young = false;
    std::vector<Entry> next;
    next.reserve(current.size());
    // The oldest (lowest in the z-order) first: the order new ones take their places in.
    for (auto it = current.rbegin(); it != current.rend(); ++it)
    {
        void* const window = *it;
        const auto known = std::ranges::find(m_windows, window, &Entry::window);
        Entry entry;
        if (known != m_windows.end())
        {
            entry = std::move(*known);
            known->window = nullptr; // taken
        }
        else
        {
            entry.window = window;
            entry.since = now;
            changed = true;
        }
        if (std::string title = providers::windowTitle(window); title != entry.title)
        {
            entry.title = std::move(title);
            changed = true;
        }
        const bool settling = now - entry.since < kSaysWhoItIs + 1s;
        young = young || settling;
        if (!entry.face || facesToo || settling)
        {
            std::wstring identity = providers::appIdentity(window);
            if (!entry.face || facesToo || identity != entry.identity)
            {
                entry.identity = std::move(identity);
                entry.face = AppFaces::instance().of(entry.identity, window);
                changed = true;
            }
        }
        m_places.try_emplace(window, m_nextPlace);
        ++m_nextPlace;
        next.push_back(std::move(entry));
    }
    // One that left (closed, hidden, on another desktop). Its place is kept while it lives.
    changed =
        changed || std::ranges::any_of(m_windows, [](const Entry& entry) { return entry.window != nullptr; });
    std::erase_if(m_places,
                  [&](const auto& place) { return IsWindow(static_cast<HWND>(place.first)) == FALSE; });
    // (One may have closed since it was listed, a moment ago: it has no place any more, and is not shown.)
    std::erase_if(next, [&](const Entry& entry) { return !m_places.contains(entry.window); });
    std::ranges::sort(next, {}, [this](const Entry& entry) { return m_places.at(entry.window); });
    m_windows = std::move(next);

    // What is in front: the window itself, or the one its dialog belongs to; ours do not count.
    void* front = GetForegroundWindow();
    DWORD process = 0;
    if (front != nullptr)
    {
        GetWindowThreadProcessId(static_cast<HWND>(front), &process);
    }
    if (process == GetCurrentProcessId())
    {
        front = m_foreground;
    }
    else if (front != nullptr && find(front) == nullptr)
    {
        front = providers::ownerWindow(front);
    }
    if (front != m_foreground)
    {
        m_foreground = front;
        changed = true;
    }
    if (const auto entry = std::ranges::find(m_windows, front, &Entry::window); entry != m_windows.end())
    {
        if (entry->used != m_uses || m_uses == 0)
        {
            entry->used = ++m_uses;
        }
        entry->attention = false;
    }
    if (young && !m_lookAgain)
    {
        m_lookAgain = true;
        slint::Timer::single_shot(kSaysWhoItIs, [this] {
            m_lookAgain = false;
            refresh();
        });
    }
    if (changed)
    {
        tell();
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
