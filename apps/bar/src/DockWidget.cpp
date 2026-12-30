#include "DockWidget.hpp"

#include "AppFaces.hpp"
#include "Tooltip.hpp"
#include "WindowList.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Apps.hpp"
#include "rmw/providers/Windows.hpp"

#include <windows.h>

#include <knownfolders.h>
#include <shlobj.h>
#include <wil/resource.h>

#include <algorithm>
#include <cstdint>
#include <cwctype>
#include <format>
#include <map>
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

std::wstring lower(std::wstring text)
{
    std::ranges::transform(text, text.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return text;
}

class DockProvider final : public Provider
{
public:
    DockProvider(const bar::Slot& slot, const Instance& instance)
        : m_property(slot.prefix + "-apps")
        , m_instance(instance)
        , m_tracker(&WindowTracker::instance())
        , m_color(settingString(*slot.item, "icons", "line") == "color")
    {
        instance->set_property(slot.prefix + "-labels", Value(settingBool(*slot.item, "labels", true)));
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
                        m_pinned.push_back({*id, comparableAppId(utf8To16Lossy(*id)), {}});
                    }
                }
            }
        }
        for (auto& app : m_pinned)
        {
            app.face = AppFaces::instance().of(utf8To16Lossy(app.id), nullptr);
        }
        instance->set_callback(slot.prefix + "-open", [this](std::span<const Value> arguments) {
            if (!arguments.empty())
            {
                if (const auto number = arguments[0].to_number();
                    number && *number >= 0 && *number < static_cast<double>(m_groups.size()))
                {
                    Tooltip::instance().hide();
                    open(m_groups[static_cast<std::size_t>(*number)]);
                }
            }
            return Value();
        });
        instance->set_callback(slot.prefix + "-hover", [this](std::span<const Value> arguments) {
            const auto number = arguments.size() == 2 ? arguments[0].to_number() : std::nullopt;
            const bool over = arguments.size() == 2 && arguments[1].to_bool().value_or(false);
            if (over && number && *number >= 0 && *number < static_cast<double>(m_keys.size()))
            {
                m_hovered = m_keys[static_cast<std::size_t>(*number)];
                Tooltip::instance().rest([this] { return tip(); });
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

    ~DockProvider() override
    {
        Tooltip::instance().hide();
        m_tracker->unsubscribe(m_subscription);
    }
    DockProvider(const DockProvider&) = delete;
    DockProvider& operator=(const DockProvider&) = delete;
    DockProvider(DockProvider&&) = delete;
    DockProvider& operator=(DockProvider&&) = delete;

private:
    struct Pinned
    {
        std::string id;      // as `rmw apps` gives it (what is opened)
        std::wstring match;  // comparableAppId
        AppFace face;
    };
    struct Group
    {
        std::string pinnedId; // empty: not pinned
        std::wstring identity;
        std::vector<void*> windows;
        std::string name;
    };

    void open(const Group& group)
    {
        if (group.windows.empty())
        {
            platform::launchAppInBackground(group.pinnedId, "bar: dock");
            return;
        }
        const auto at = std::ranges::find(group.windows, m_tracker->foreground());
        if (at == group.windows.end() || group.windows.size() == 1)
        {
            // Not in front: forward. Its only window in front: minimized (what a taskbar does).
            WindowTracker::activate(at == group.windows.end() ? group.windows.front() : *at);
            return;
        }
        // Several windows, one in front: the next one, one click each.
        const auto next = std::next(at) == group.windows.end() ? group.windows.begin() : std::next(at);
        WindowTracker::activate(*next);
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
        const auto& windows = m_tracker->windows();
        for (void* const window : m_groups[index].windows | std::views::take(kMaxTipTitles))
        {
            const auto entry = std::ranges::find(windows, window, &WindowTracker::Entry::window);
            if (entry != windows.end() && !entry->title.empty())
            {
                text += (text.empty() ? "" : "\r\n") + entry->title;
            }
        }
        return text.empty() ? m_groups[index].name : text;
    }

    std::wstring identityOf(void* window)
    {
        if (const auto known = m_identities.find(window); known != m_identities.end())
        {
            return known->second;
        }
        return m_identities.emplace(window, lower(providers::appIdentity(window))).first->second;
    }

    void update()
    {
        std::vector<Group> groups;
        groups.reserve(m_pinned.size() + m_tracker->windows().size());
        for (const auto& app : m_pinned)
        {
            groups.push_back({app.id, app.match, {}, {}});
        }
        std::map<void*, std::wstring> seen;
        std::map<void*, const WindowTracker::Entry*> entries;
        for (const auto& entry : m_tracker->windows())
        {
            const std::wstring identity = identityOf(entry.window);
            seen.emplace(entry.window, identity);
            entries.emplace(entry.window, &entry);
            auto group = std::ranges::find_if(groups, [&](const Group& g) {
                return !identity.empty() && g.identity == identity;
            });
            if (group == groups.end())
            {
                groups.push_back({{}, identity, {}, {}});
                group = std::prev(groups.end());
            }
            group->windows.push_back(entry.window);
        }
        m_identities = std::move(seen); // windows that closed are forgotten

        std::vector<std::wstring> keys;
        std::vector<Value> rows;
        void* front = m_tracker->foreground();
        const auto shown = m_instance.lock();
        const int side = shown ? AppFaces::sideIn(*shown) : 0;
        for (std::size_t i = 0; i < groups.size(); ++i)
        {
            Group& group = groups[i];
            const WindowTracker::Entry* first = group.windows.empty() ? nullptr : entries[group.windows.front()];
            const auto pinned = std::ranges::find(m_pinned, group.pinnedId, &Pinned::id);
            AppFace face = pinned != m_pinned.end() && !group.pinnedId.empty() ? pinned->face : AppFace();
            if (first != nullptr && face.line.empty() && (!face.picture || face.picture->empty()))
            {
                face = first->face;
            }
            if (face.name.empty())
            {
                face.name = group.pinnedId;
            }
            group.name = face.name;
            slint::interpreter::Struct item{
                {"id", Value(static_cast<double>(i))},
                {"running", Value(!group.windows.empty())},
                {"active", Value(std::ranges::find(group.windows, front) != group.windows.end())},
                {"count", Value(static_cast<double>(group.windows.size()))},
            };
            AppFaces::show(item, face, m_color, side);
            rows.emplace_back(item);
            // What names an icon from one update to the next: its pin, its app, or (no app known) its window.
            keys.push_back(!group.pinnedId.empty() ? L"pin:" + utf8To16Lossy(group.pinnedId)
                           : !group.identity.empty()
                               ? L"app:" + group.identity
                               : std::format(L"window:{}", reinterpret_cast<std::uintptr_t>(group.windows.front())));
        }
        m_groups = std::move(groups);
        const bool fresh = m_model == nullptr;
        if (fresh)
        {
            m_model = std::make_shared<slint::VectorModel<Value>>();
        }
        syncRows(*m_model, m_keys, std::move(keys), rows);
        if (auto instance = m_instance.lock(); instance && fresh)
        {
            (*instance)->set_property(m_property, Value(std::shared_ptr<slint::Model<Value>>(m_model)));
        }
    }

    std::string m_property;
    slint::ComponentWeakHandle<slint::interpreter::ComponentInstance> m_instance;
    WindowTracker* m_tracker;
    bool m_color = false; // the apps' own icons
    std::wstring m_hovered; // its key
    std::vector<Pinned> m_pinned;
    std::vector<Group> m_groups; // what the shown icons are, in order
    std::shared_ptr<slint::VectorModel<Value>> m_model; // one for good: its rows change in place
    std::vector<std::wstring> m_keys;
    std::map<void*, std::wstring> m_identities;
    std::size_t m_subscription = 0;
};

} // namespace

std::wstring comparableAppId(std::wstring_view id)
{
    // "{GUID}\\path\\app.exe": a known folder and a path inside it (a desktop app's id).
    if (id.size() > 39 && id.front() == L'{' && id[37] == L'}' && id[38] == L'\\')
    {
        GUID folder{};
        const std::wstring guid(id.substr(0, 38));
        if (SUCCEEDED(CLSIDFromString(guid.c_str(), &folder)))
        {
            wil::unique_cotaskmem_string path;
            if (SUCCEEDED(SHGetKnownFolderPath(folder, KF_FLAG_DEFAULT, nullptr, &path)))
            {
                return lower(std::wstring(path.get()) + std::wstring(id.substr(38)));
            }
        }
    }
    return lower(std::wstring(id));
}

std::unique_ptr<Provider> makeDockProvider(const bar::Slot& slot, const Instance& instance)
{
    return std::make_unique<DockProvider>(slot, instance);
}

} // namespace rmw::barapp
