#include "DockWidget.hpp"

#include "AppFaces.hpp"
#include "BarWindow.hpp"
#include "PopupMenu.hpp"
#include "Tooltip.hpp"
#include "WindowList.hpp"
#include "WorkspacesWidget.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Apps.hpp"
#include "rmw/providers/Windows.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cwctype>
#include <format>
#include <memory>
#include <optional>
#include <ranges>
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
        if (const auto* pinned = slot.item->config.find("pinned"))
        {
            if (const auto* list = std::get_if<domain::Value::Array>(&pinned->data))
            {
                for (const auto& entry : *list)
                {
                    const auto* id = std::get_if<std::string>(&entry.data);
                    if (id != nullptr && !id->empty() && id->size() < 512 && m_pinned.size() < kMaxPinned &&
                        std::ranges::find(m_pinned, *id, &Pinned::id) == m_pinned.end()) // once each
                    {
                        pin(*id);
                    }
                }
            }
        }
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
        instance->set_callback(m_prefix + "-hover", [this](std::span<const Value> arguments) {
            const auto number = arguments.size() == 2 ? arguments[0].to_number() : std::nullopt;
            const bool over = arguments.size() == 2 && arguments[1].to_bool().value_or(false);
            if (over && number && *number >= 0 && *number < static_cast<double>(m_keys.size()))
            {
                m_hovered = m_keys[static_cast<std::size_t>(*number)];
                Tooltip::instance().rest([this] { return tip(); });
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
                const Group group = m_groups[static_cast<std::size_t>(*app)];
                const auto to = static_cast<std::size_t>(*place);
                if (group.pinnedId.empty())
                {
                    pinAt(group, to); // its place is the person's now
                }
                else if (!m_pinned.empty())
                {
                    move(group.pinnedId, std::min(to, m_pinned.size() - 1));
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
            }
            if (std::ranges::find(m_groups[i].windows, m_tracker->foreground()) != m_groups[i].windows.end())
            {
                out.current = static_cast<int>(i);
            }
        }
        out.others = m_groups.size() - out.pinned.size();
        return out;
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
        std::shared_ptr<const AppFace> face;
    };
    struct Group
    {
        std::string pinnedId;  // empty: not pinned
        std::wstring identity; // to compare
        std::wstring raw;      // as its windows say it
        std::vector<void*> windows;
        std::string name;
    };

    // On that bar.
    [[nodiscard]] bool isOn(const Instance& instance) const
    {
        const auto mine = m_instance.lock();
        return mine && &**mine == &*instance;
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
            if (dock != this && dock->m_others && dock->isOn(*mine))
            {
                dock->update();
            }
        }
    }

    // Pinned from now on, at that place among the pinned ones: by the id Start lists it with, which opens it
    // again (looked for in the background).
    void pinAt(const Group& group, std::size_t place)
    {
        if (group.raw.empty())
        {
            return;
        }
        platform::findAppInBackground(group.raw, [alive = std::weak_ptr<int>(m_alive), this,
                                                  place](std::string found) {
            slint::invoke_from_event_loop([alive, this, place, found = std::move(found)] {
                if (alive.expired())
                {
                    return;
                }
                if (found.empty())
                {
                    log::warn("bar: dock: Start does not list that app: it cannot be pinned");
                    return;
                }
                if (m_pinned.size() < kMaxPinned &&
                    std::ranges::find(m_pinned, found, &Pinned::id) == m_pinned.end())
                {
                    pin(found);
                    const auto to =
                        m_pinned.begin() + static_cast<std::ptrdiff_t>(std::min(place, m_pinned.size() - 1));
                    std::rotate(to, m_pinned.end() - 1, m_pinned.end());
                    keepPins();
                }
            });
        });
    }

    void pin(const std::string& id)
    {
        const std::wstring wide = utf8To16Lossy(id);
        m_pinned.push_back({id, platform::comparableAppId(wide), AppFaces::instance().of(wide, nullptr)});
    }

    // A pinned app let go at another place of the dock.
    void move(const std::string& id, std::size_t place)
    {
        const auto from = std::ranges::find(m_pinned, id, &Pinned::id);
        if (from == m_pinned.end() || id.empty())
        {
            return;
        }
        const auto to = m_pinned.begin() + static_cast<std::ptrdiff_t>(place);
        if (from < to)
        {
            std::rotate(from, from + 1, to + 1);
        }
        else
        {
            std::rotate(to, from, from + 1);
        }
        keepPins();
    }

    void open(const Group& group)
    {
        if (group.windows.empty())
        {
            platform::launchAppInBackground(group.pinnedId, "bar: dock");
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
            platform::launchAppInBackground(group.pinnedId, "bar: dock");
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
            **instance, barWindowOf(*instance), std::move(rows),
            [this, group](std::string_view id) { chosen(group, id); }, this);
    }

    void chosen(const Group& group, std::string_view id)
    {
        if (id == "new")
        {
            openAnother(group);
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
            std::erase_if(m_pinned, [&](const Pinned& app) { return app.id == group.pinnedId; });
            keepPins();
        }
        else if (id == "pin")
        {
            pinAt(group, m_pinned.size());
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
        domain::Value::Array list;
        for (const Pinned& app : m_pinned)
        {
            list.push_back(domain::Value{app.id});
        }
        if (const auto instance = m_instance.lock())
        {
            editItem(*instance, m_zone, m_index, [list = std::move(list)](domain::BarItem& item) {
                setSetting(item, "pinned", domain::Value{list});
            });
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
            groups.push_back({app.id, app.match, {}, {}, {}});
        }
        for (const auto& entry : m_tracker->windows())
        {
            const std::wstring identity = lower(entry.identity);
            auto group = std::ranges::find_if(
                groups, [&](const Group& g) { return !identity.empty() && g.identity == identity; });
            if (group == groups.end())
            {
                if (!m_others || elsewhere(identity, *shown))
                {
                    continue;
                }
                groups.push_back({{}, identity, {}, {}, {}});
                group = std::prev(groups.end());
            }
            group->raw = entry.identity;
            group->windows.push_back(entry.window);
        }

        std::vector<Group> listed; // the ones with a face: what a row's number says
        std::vector<std::wstring> keys;
        std::vector<Value> rows;
        void* front = m_tracker->foreground();
        const int side = AppFaces::sideIn(*shown);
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
            // What names an icon from one update to the next: its pin, its app, or (no app known) its window.
            keys.push_back(
                !group.pinnedId.empty() ? L"pin:" + utf8To16Lossy(group.pinnedId)
                : !group.identity.empty()
                    ? L"app:" + group.identity
                    : std::format(L"window:{}", reinterpret_cast<std::uintptr_t>(group.windows.front())));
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
            (*shown)->set_property(m_prefix + "-apps", Value(std::shared_ptr<slint::Model<Value>>(m_model)));
        }
        (*shown)->set_property(m_prefix + "-current", Value(static_cast<double>(current)));
        (*shown)->set_property(m_prefix + "-pins",
                               Value(static_cast<double>(std::ranges::count_if(
                                   m_groups, [](const Group& g) { return !g.pinnedId.empty(); }))));
        if (!m_hovered.empty() && std::ranges::find(m_keys, m_hovered) == m_keys.end())
        {
            m_hovered.clear(); // it went away under the mouse: its tip would stay for ever
            Tooltip::instance().hide();
        }
    }

    std::string m_prefix;
    std::size_t m_zone;
    std::size_t m_index;
    slint::ComponentWeakHandle<slint::interpreter::ComponentInstance> m_instance;
    WindowTracker* m_tracker;
    bool m_color = true;                              // the apps' own icons
    bool m_others = true;                             // the open apps that are not pinned, too
    static inline std::vector<DockProvider*> s_docks; // every dock there is (one thread: the bars')
    std::wstring m_hovered;                           // its key
    std::vector<Pinned> m_pinned;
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

std::string dockAppName(std::string_view id)
{
    return DockProvider::nameOf(id);
}

} // namespace rmw::barapp
