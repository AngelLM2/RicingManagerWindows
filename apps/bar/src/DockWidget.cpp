#include "DockWidget.hpp"

#include "AppFaces.hpp"
#include "BarWindow.hpp"
#include "Folders.hpp"
#include "PopupMenu.hpp"
#include "Tooltip.hpp"
#include "WindowList.hpp"
#include "WorkspacesWidget.hpp"

#include "rmw/bar/Shelf.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Apps.hpp"
#include "rmw/providers/Windows.hpp"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cwctype>
#include <deque>
#include <format>
#include <memory>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr std::size_t kMaxPinned = 32;
constexpr std::size_t kMaxTipTitles = 8;
constexpr std::size_t kMaxMenuWindows = 8;

std::wstring lower(std::wstring text)
{
    std::ranges::transform(text, text.begin(),
                           [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return text;
}

class DockProvider final : public Provider
{
public:
    DockProvider(const bar::Slot& slot, const Instance& instance)
        : m_prefix(slot.prefix)
        , m_zone(slot.zone)
        , m_index(slot.index)
        , m_instance(instance)
        , m_tracker(&WindowTracker::instance())
        , m_color(settingString(*slot.item, "icons", "color") != "line")
        , m_others(settingBool(*slot.item, "others", true))
    {
        s_docks.push_back(this);
        instance->set_property(m_prefix + "-labels", Value(settingBool(*slot.item, "labels", !m_color)));
        instance->set_property(m_prefix + "-filled", Value(!m_color));
        follow(bar::pinsOf(*slot.item));
        const auto on = [&](const char* callback, void (DockProvider::*act)(const Group&)) {
            instance->set_callback(m_prefix + callback, [this, act](std::span<const Value> arguments) {
                const auto number = arguments.empty() ? std::nullopt : arguments[0].to_number();
                if (number && *number >= 0 && *number < static_cast<double>(m_groups.size()))
                {
                    Tooltip::instance().hide();
                    const Group group =
                        m_groups[static_cast<std::size_t>(*number)]; // what it does may change the list
                    (this->*act)(group);
                }
                return Value();
            });
        };
        on("-open", &DockProvider::open);
        on("-middle", &DockProvider::openAnother);
        on("-context", &DockProvider::menu);
        instance->set_callback(m_prefix + "-more", [this](std::span<const Value> arguments) {
            more(firstHidden(arguments, m_groups.size()));
            return Value();
        });
        instance->set_callback(m_prefix + "-hover", [this](std::span<const Value> arguments) {
            const auto number = arguments.size() == 2 ? arguments[0].to_number() : std::nullopt;
            const bool over = arguments.size() == 2 && arguments[1].to_bool().value_or(false);
            if (over && number && *number >= 0 && *number < static_cast<double>(m_keys.size()))
            {
                m_hovered = m_keys[static_cast<std::size_t>(*number)];
                Tooltip::instance().rest([this] { return tip(); });
                // (Known by the time its menu is asked for.)
                if (static_cast<std::size_t>(*number) < m_groups.size())
                {
                    const Group& under = m_groups[static_cast<std::size_t>(*number)];
                    platform::askAdmin(under.pinnedId, under.raw);
                }
            }
            else if (!over)
            {
                m_hovered.clear();
                Tooltip::instance().hide();
            }
            return Value();
        });
        instance->set_callback(m_prefix + "-carried", [this](std::span<const Value> arguments) {
            const auto app = arguments.size() == 2 ? arguments[0].to_number() : std::nullopt;
            const auto place = arguments.size() == 2 ? arguments[1].to_number() : std::nullopt;
            if (app && place && *app >= 0 && *place >= 0 && *app < static_cast<double>(m_groups.size()) &&
                *place < static_cast<double>(m_groups.size()))
            {
                // (Kept: what follows makes the list again.)
                const bar::Shelf::Key key = m_groups[static_cast<std::size_t>(*app)].key;
                const bar::Shelf::Key onto = m_groups[static_cast<std::size_t>(*place)].key;
                if (m_shelf.carry(key, onto))
                {
                    keepPins();
                }
                else
                {
                    update();
                    tellTwins();
                }
            }
            return Value();
        });
        m_subscription = m_tracker->subscribe([this] { update(); });
        update();
        updateSiblings();
    }

    ~DockProvider() override
    {
        std::erase(s_docks, this);
        Tooltip::instance().hide();
        PopupMenu::instance().forget(this);
        m_tracker->unsubscribe(m_subscription);
    }
    DockProvider(const DockProvider&) = delete;
    DockProvider& operator=(const DockProvider&) = delete;
    DockProvider(DockProvider&&) = delete;
    DockProvider& operator=(DockProvider&&) = delete;

    static DockProvider* at(const Instance& instance, std::string_view prefix)
    {
        const auto dock = std::ranges::find_if(
            s_docks, [&](const DockProvider* one) { return one->m_prefix == prefix && one->isOn(instance); });
        return dock != s_docks.end() ? *dock : nullptr;
    }

    [[nodiscard]] DockShows shows() const
    {
        DockShows out;
        for (std::size_t i = 0; i < m_groups.size(); ++i)
        {
            if (!m_groups[i].pinnedId.empty())
            {
                out.pinned.push_back(m_groups[i].pinnedId);
                const auto place =
                    std::ranges::find(m_shelf.pins(), m_groups[i].key) - m_shelf.pins().begin();
                out.before += std::cmp_less(place, m_shelf.before()) ? 1U : 0U;
            }
            if (std::ranges::find(m_groups[i].windows, m_tracker->foreground()) != m_groups[i].windows.end())
            {
                out.current = static_cast<int>(i);
            }
        }
        out.others = m_groups.size() - out.pinned.size();
        return out;
    }

    void wear(const bar::DockPins& told)
    {
        const bar::DockPins before = pins();
        follow(told);
        if (pins() != before)
        {
            update();
            updateSiblings();
        }
    }

    static void together(bool on)
    {
        if (std::exchange(s_together, on) != on)
        {
            for (DockProvider* const dock : std::vector(s_docks))
            {
                dock->update();
            }
        }
    }

    static std::string nameOf(std::string_view id)
    {
        for (const DockProvider* dock : s_docks)
        {
            const auto group = std::ranges::find(dock->m_groups, id, &Group::pinnedId);
            if (group != dock->m_groups.end())
            {
                return group->name;
            }
        }
        return {};
    }

private:
    struct Pinned
    {
        std::string id;     // as `rmw apps` gives it (what is opened)
        std::wstring match; // platform::comparableAppId
        bar::Shelf::Key key;
        std::shared_ptr<const AppFace> face;
    };
    struct Group
    {
        std::string pinnedId;  // empty: not pinned
        std::wstring identity; // to compare
        std::wstring raw;      // as its windows say it
        bar::Shelf::Key
            key; // what names it from one update to the next: its app, or (no app known) its window
        std::vector<void*> windows;
        std::string name;
    };

    // The order a dock had, for the one that takes its place as the bar is made again, and for the same dock
    // on another monitor.
    struct Kept
    {
        std::string dock;
        std::vector<bar::Shelf::Key> seen;
    };

    [[nodiscard]] bar::DockPins pins() const
    {
        bar::DockPins out;
        for (const auto& key : m_shelf.pins())
        {
            if (const auto app = std::ranges::find(m_pinned, key, &Pinned::key); app != m_pinned.end())
            {
                out.ids.push_back(app->id);
            }
        }
        out.before = m_shelf.before();
        return out;
    }

    // Which dock of which bar this is, as far as its apps tell.
    [[nodiscard]] std::string title() const
    {
        const bar::DockPins mine = pins();
        std::string text = std::format("{}|{}", m_prefix, mine.before);
        for (const auto& id : mine.ids)
        {
            text += "|" + id;
        }
        return text;
    }

    void follow(const bar::DockPins& told)
    {
        std::vector<Pinned> now;
        std::vector<bar::Shelf::Key> keys;
        std::size_t before = 0;
        for (std::size_t i = 0; i < told.ids.size() && now.size() < kMaxPinned; ++i)
        {
            if (told.ids[i].size() >= 512)
            {
                continue;
            }
            const auto known = std::ranges::find(m_pinned, told.ids[i], &Pinned::id);
            now.push_back(known != m_pinned.end() ? *known : pinned(told.ids[i]));
            if (std::ranges::find(keys, now.back().key) != keys.end())
            {
                now.back().key = L"pin:" + utf8To16Lossy(told.ids[i]); // the same app under two names
            }
            keys.push_back(now.back().key);
            before += i < told.before ? 1U : 0U;
        }
        m_pinned = std::move(now);
        m_shelf.setPins(std::move(keys), before);
        if (const auto kept = std::ranges::find(s_kept, title(), &Kept::dock); kept != s_kept.end())
        {
            m_shelf.remember(kept->seen);
        }
    }

    void keepOrder()
    {
        constexpr std::size_t kMostKept = 16;
        const std::string mine = title();
        std::erase_if(s_kept, [&](const Kept& kept) { return kept.dock == mine; });
        s_kept.push_front({mine, m_shelf.seen()});
        if (s_kept.size() > kMostKept)
        {
            s_kept.pop_back();
        }
    }

    // The same dock on the other monitors: an app that is only open was moved (the rice says nothing of it).
    void tellTwins()
    {
        const std::string mine = title();
        for (DockProvider* const dock : std::vector(s_docks))
        {
            if (dock != this && dock->title() == mine)
            {
                dock->m_shelf.remember(m_shelf.seen());
                dock->update();
            }
        }
    }

    // On that bar.
    [[nodiscard]] bool isOn(const Instance& instance) const
    {
        const auto mine = m_instance.lock();
        return mine && mine == instance;
    }

    // Another dock of this bar has the app to itself.
    [[nodiscard]] bool elsewhere(const std::wstring& identity, const Instance& instance) const
    {
        return std::ranges::any_of(s_docks, [&](const DockProvider* dock) {
            return dock != this && !dock->m_others && dock->isOn(instance) &&
                   std::ranges::find(dock->m_pinned, identity, &Pinned::match) != dock->m_pinned.end();
        });
    }

    void updateSiblings()
    {
        const auto mine = m_instance.lock();
        if (m_others || !mine)
        {
            return; // only what an app put by itself takes from the others matters to them
        }
        for (DockProvider* const dock : std::vector(s_docks))
        {
            if (dock != this && dock->m_others && dock->isOn(mine))
            {
                dock->update();
            }
        }
    }

    // Pinned from now on, where it stands: by the id Start lists it with, which opens it again (looked for in
    // the background).
    void pinHere(const Group& group)
    {
        if (group.raw.empty())
        {
            return;
        }
        platform::findAppInBackground(
            group.raw, [alive = std::weak_ptr<int>(m_alive), this, key = group.key](std::string found) {
                slint::invoke_from_event_loop([alive, this, key, found = std::move(found)] {
                    if (alive.expired())
                    {
                        return;
                    }
                    if (found.empty())
                    {
                        log::warn("bar: dock: Start does not list that app: it cannot be pinned");
                        return;
                    }
                    if (m_pinned.size() >= kMaxPinned ||
                        std::ranges::find(m_pinned, found, &Pinned::id) != m_pinned.end())
                    {
                        return;
                    }
                    m_pinned.push_back(pinned(found));
                    const bar::Shelf::Key its = m_pinned.back().key;
                    m_shelf.pin(its);
                    if (its != key)
                    {
                        m_shelf.carry(its, key); // Start and its windows call it by two names
                    }
                    keepPins();
                });
            });
    }

    [[nodiscard]] static Pinned pinned(const std::string& id)
    {
        const std::wstring wide = utf8To16Lossy(id);
        std::wstring match = platform::comparableAppId(wide);
        bar::Shelf::Key key = match.empty() ? L"pin:" + wide : match;
        return {id, std::move(match), std::move(key), AppFaces::instance().of(wide, nullptr)};
    }

    void open(const Group& group)
    {
        // As on Windows' taskbar: with Ctrl and Shift held, as administrator.
        if (GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_SHIFT) < 0 &&
            platform::opensAsAdmin(group.pinnedId, group.raw))
        {
            platform::launchAsAdminInBackground(group.pinnedId, group.raw, "bar: dock");
            return;
        }
        if (group.windows.empty())
        {
            folders::launch(group.pinnedId, "bar: dock");
            return;
        }
        const auto at = std::ranges::find(group.windows, m_tracker->foreground());
        if (at == group.windows.end())
        {
            // Not in front: the one that was last.
            WindowTracker::activate(*std::ranges::max_element(group.windows, {}, [this](void* window) {
                const auto* entry = m_tracker->find(window);
                return entry != nullptr ? entry->used : 0;
            }));
            return;
        }
        if (group.windows.size() == 1)
        {
            WindowTracker::activate(*at); // its only window, in front: minimized (what a taskbar does)
            return;
        }
        // Several windows, one in front: the next one, one click each.
        const auto next = std::next(at) == group.windows.end() ? group.windows.begin() : std::next(at);
        WindowTracker::activate(*next);
    }

    void openAnother(const Group& group)
    {
        if (!group.pinnedId.empty())
        {
            folders::launch(group.pinnedId, "bar: dock");
        }
        else
        {
            platform::launchAnotherInBackground(group.raw, "bar: dock");
        }
    }

    void menu(const Group& group)
    {
        const auto instance = m_instance.lock();
        if (!instance)
        {
            return;
        }
        BarWindow::contextTaken();
        const bool pt = portuguese();
        std::vector<PopupRow> rows = {{.label = group.name, .heading = true}};
        if (group.windows.size() > 1)
        {
            for (std::size_t i = 0; i < std::min(group.windows.size(), kMaxMenuWindows); ++i)
            {
                const auto* entry = m_tracker->find(group.windows[i]);
                rows.push_back({.id = std::format("window:{}", i),
                                .label = entry != nullptr ? entry->title : std::string(),
                                .icon = "window",
                                .checked = group.windows[i] == m_tracker->foreground()});
            }
            rows.emplace_back();
        }
        rows.push_back({.id = "new",
                        .label = group.windows.empty() ? (pt ? "Abrir" : "Open")
                                                       : (pt ? "Abrir outra janela" : "Open another window"),
                        .icon = "plus"});
        platform::askAdmin(group.pinnedId, group.raw);
        if (platform::opensAsAdmin(group.pinnedId, group.raw))
        {
            rows.push_back({.id = "admin",
                            .label = pt ? "Abrir como administrador" : "Open as administrator",
                            .icon = "shield"});
        }
        if (!group.pinnedId.empty())
        {
            rows.push_back(
                {.id = "unpin", .label = pt ? "Soltar da barra" : "Unpin from the bar", .icon = "pin"});
        }
        else if (!group.raw.empty())
        {
            rows.push_back({.id = "pin", .label = pt ? "Fixar na barra" : "Pin to the bar", .icon = "pin"});
        }
        if (!group.windows.empty())
        {
            rows.emplace_back();
            rows.push_back({.id = "close",
                            .label = group.windows.size() > 1
                                         ? (pt ? "Fechar todas as janelas" : "Close every window")
                                         : (pt ? "Fechar janela" : "Close window"),
                            .icon = "close",
                            .danger = true});
        }
        PopupMenu::instance().show(
            *instance, barWindowOf(instance), std::move(rows),
            [this, group](std::string_view id) { chosen(group, id); }, this);
    }

    // The apps the bar has no room for (RmwRoom), by name: one of them comes forward, or opens.
    void more(std::size_t from)
    {
        const auto instance = m_instance.lock();
        if (!instance || from >= m_groups.size())
        {
            return;
        }
        Tooltip::instance().hide();
        std::vector<PopupRow> rows;
        std::vector<bar::Shelf::Key> keys; // the apps may be others by the time one is chosen
        for (std::size_t i = from; i < m_groups.size(); ++i)
        {
            keys.push_back(m_groups[i].key);
            rows.push_back({.id = std::to_string(i - from),
                            .label = m_groups[i].name,
                            .icon = "window",
                            .checked = std::ranges::find(m_groups[i].windows, m_tracker->foreground()) !=
                                       m_groups[i].windows.end()});
        }
        PopupMenu::instance().show(
            *instance, barWindowOf(instance), std::move(rows),
            [this, keys = std::move(keys)](std::string_view id) {
                std::size_t which = 0;
                if (std::from_chars(id.data(), id.data() + id.size(), which).ec != std::errc{} ||
                    which >= keys.size())
                {
                    return;
                }
                if (const auto group = std::ranges::find(m_groups, keys[which], &Group::key);
                    group != m_groups.end())
                {
                    open(Group(*group)); // what it does may change the list
                }
            },
            this);
    }

    void chosen(const Group& group, std::string_view id)
    {
        if (id == "new")
        {
            openAnother(group);
        }
        else if (id == "admin")
        {
            platform::launchAsAdminInBackground(group.pinnedId, group.raw, "bar: dock");
        }
        else if (id == "close")
        {
            for (void* const window : group.windows)
            {
                providers::closeWindow(window);
            }
        }
        else if (id == "unpin")
        {
            m_shelf.unpin(group.key);
            std::erase_if(m_pinned, [&](const Pinned& app) { return app.id == group.pinnedId; });
            keepPins();
        }
        else if (id == "pin")
        {
            pinHere(group);
        }
        else if (id.starts_with("window:"))
        {
            std::size_t which = 0;
            const std::string_view number = id.substr(7);
            if (std::from_chars(number.data(), number.data() + number.size(), which).ec == std::errc{} &&
                which < group.windows.size())
            {
                providers::focusWindow(group.windows[which]);
            }
        }
    }

    // On the bar now, and in the rice's file.
    void keepPins()
    {
        update();
        updateSiblings();
        if (const auto instance = m_instance.lock())
        {
            editItem(instance, m_zone, m_index,
                     [now = pins()](domain::BarItem& item) { bar::setPins(item, now); });
        }
    }

    // What rests under the mouse: the app's windows by their titles, or its name.
    [[nodiscard]] std::string tip() const
    {
        const auto at = std::ranges::find(m_keys, m_hovered);
        const auto index = static_cast<std::size_t>(at - m_keys.begin());
        if (at == m_keys.end() || index >= m_groups.size())
        {
            return {};
        }
        std::string text;
        for (void* const window : m_groups[index].windows | std::views::take(kMaxTipTitles))
        {
            const auto* entry = m_tracker->find(window);
            if (entry != nullptr && !entry->title.empty())
            {
                text += (text.empty() ? "" : "\n") + entry->title;
            }
        }
        return text.empty() ? m_groups[index].name : text;
    }

    void update()
    {
        const auto shown = m_instance.lock();
        if (!shown)
        {
            return;
        }
        std::vector<Group> groups;
        groups.reserve(m_pinned.size() + m_tracker->windows().size());
        for (const auto& app : m_pinned)
        {
            groups.push_back({app.id, app.match, {}, app.key, {}, {}});
        }
        for (const auto& entry : m_tracker->windows())
        {
            const std::wstring identity = lower(entry.identity);
            auto group = std::ranges::find_if(
                groups, [&](const Group& g) { return !identity.empty() && g.identity == identity; });
            if (group == groups.end())
            {
                if (!m_others || elsewhere(identity, shown))
                {
                    continue;
                }
                groups.push_back(
                    {{},
                     identity,
                     {},
                     !identity.empty()
                         ? identity
                         : std::format(L"window:{}", reinterpret_cast<std::uintptr_t>(entry.window)),
                     {},
                     {}});
                group = std::prev(groups.end());
            }
            group->raw = entry.identity;
            group->windows.push_back(entry.window);
        }

        // Where each was carried to.
        std::vector<bar::Shelf::Key> open;
        for (const Group& group : groups)
        {
            if (group.pinnedId.empty())
            {
                open.push_back(group.key);
            }
        }
        const auto order = s_together ? m_shelf.together(open) : m_shelf.arrange(open);
        std::ranges::stable_sort(groups, {}, [&](const Group& group) {
            return std::ranges::distance(order.begin(), std::ranges::find(order, group.key));
        });
        if (!s_together)
        {
            keepOrder();
        }

        std::vector<Group> listed; // the ones with a face: what a row's number says
        std::vector<std::wstring> keys;
        std::vector<Value> rows;
        void* front = m_tracker->foreground();
        const int side = AppFaces::sideIn(shown);
        int current = -1;
        for (Group& group : groups)
        {
            const WindowTracker::Entry* first =
                group.windows.empty() ? nullptr : m_tracker->find(group.windows.front());
            const auto pinned = std::ranges::find(m_pinned, group.pinnedId, &Pinned::id);
            // A pin has its face by the id Start gives it; that of its windows when there is no such icon.
            std::shared_ptr<const AppFace> face = pinned != m_pinned.end() && !group.pinnedId.empty()
                                                      ? pinned->face
                                                  : first != nullptr ? first->face
                                                                     : nullptr;
            if (first != nullptr && face != nullptr && face->line.empty() && face->picture->missing(side))
            {
                face = first->face;
            }
            if (face == nullptr)
            {
                continue;
            }
            group.name = face->name.empty() ? group.pinnedId : face->name;
            const bool active = std::ranges::find(group.windows, front) != group.windows.end();
            if (active)
            {
                current = static_cast<int>(rows.size());
            }
            slint::interpreter::Struct item{
                {"id", Value(static_cast<double>(rows.size()))},
                {"running", Value(!group.windows.empty())},
                {"active", Value(active)},
                {"attention", Value(std::ranges::any_of(group.windows,
                                                        [this](void* window) {
                                                            const auto* entry = m_tracker->find(window);
                                                            return entry != nullptr && entry->attention;
                                                        }))},
                {"count", Value(static_cast<double>(group.windows.size()))},
            };
            AppFaces::show(item, *face, m_color, side);
            item.set_field("name", Value(slint::SharedString(group.name)));
            rows.emplace_back(item);
            keys.push_back(group.key);
            listed.push_back(std::move(group));
        }
        m_groups = std::move(listed);
        const bool fresh = m_model == nullptr;
        if (fresh)
        {
            m_model = std::make_shared<slint::VectorModel<Value>>();
        }
        syncRows(*m_model, m_keys, std::move(keys), rows);
        if (fresh)
        {
            shown->set_rows(m_prefix + "-apps", m_model);
        }
        shown->set_property(m_prefix + "-current", Value(static_cast<double>(current)));
        if (!m_hovered.empty() && std::ranges::find(m_keys, m_hovered) == m_keys.end())
        {
            m_hovered.clear(); // it went away under the mouse: its tip would stay for ever
            Tooltip::instance().hide();
        }
    }

    std::string m_prefix;
    std::size_t m_zone;
    std::size_t m_index;
    std::weak_ptr<BuiltUi> m_instance;
    WindowTracker* m_tracker;
    bool m_color = true;                              // the apps' own icons
    bool m_others = true;                             // the open apps that are not pinned, too
    static inline std::vector<DockProvider*> s_docks; // every dock there is (one thread: the bars')
    static inline std::deque<Kept> s_kept;            // the last ones first
    static inline bool s_together = false;            // docksTogether()
    std::wstring m_hovered;                           // its key
    std::vector<Pinned> m_pinned;                     // in any order: m_shelf has it
    bar::Shelf m_shelf;
    std::vector<Group> m_groups;                        // what the shown icons are, in order
    std::shared_ptr<slint::VectorModel<Value>> m_model; // one for good: its rows change in place
    std::vector<std::wstring> m_keys;
    std::shared_ptr<int> m_alive = std::make_shared<int>(0); // what comes back from other threads asks for it
    std::size_t m_subscription = 0;
};

} // namespace

std::unique_ptr<Provider> makeDockProvider(const bar::Slot& slot, const Instance& instance)
{
    return std::make_unique<DockProvider>(slot, instance);
}

DockShows dockShows(const Instance& instance, std::string_view prefix)
{
    const DockProvider* const dock = DockProvider::at(instance, prefix);
    return dock != nullptr ? dock->shows() : DockShows{};
}

void dockWears(const Instance& instance, std::string_view prefix, const bar::DockPins& pins)
{
    if (DockProvider* const dock = DockProvider::at(instance, prefix))
    {
        dock->wear(pins);
    }
}

void docksTogether(bool on)
{
    DockProvider::together(on);
}

std::string dockAppName(std::string_view id)
{
    return DockProvider::nameOf(id);
}

} // namespace rmw::barapp
