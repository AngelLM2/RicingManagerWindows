// The plugins page of the settings window: what it shows (the installed ones, the ones that come with the app, the
// chosen one in the look) and what it does.
#include "SettingsApp.hpp"

#include "Weather.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/domain/Color.hpp"
#include "rmw/domain/PathRules.hpp"
#include "rmw/domain/PluginApi.hpp"
#include "rmw/json/Json.hpp"
#include "rmw/platform/FileSystem.hpp"
#include "rmw/platform/Pipe.hpp"
#include "rmw/plugins/HostPlan.hpp"
#include "rmw/plugins/PluginFiles.hpp"
#include "rmw/settings/PluginShelf.hpp"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <format>
#include <iterator>
#include <tuple>
#include <utility>

namespace rmw::settingsapp
{
namespace
{

namespace fs = std::filesystem;
using ipc::Json;
using namespace std::chrono_literals;

// A creature's pictures (plugins/examples/brasa): four rows of twelve.
constexpr std::uint32_t kSheetWidth = 1008;
constexpr std::uint32_t kSheetHeight = 336;
constexpr std::size_t kCityMaxBytes = 80;

std::string text(const slint::SharedString& value)
{
    return std::string(std::string_view(value));
}

slint::SharedString shared(std::string_view value)
{
    return {value};
}

fs::path folderOf(const Json& entry)
{
    return {utf8To16Lossy(json::stringOr(entry, "folder", ""))};
}

// The rows a page shows, made into `rows` where they are: a button under the mouse stays there.
template <class T>
void follow(slint::VectorModel<T>& model, const std::vector<T>& rows)
{
    while (model.row_count() > rows.size())
    {
        model.erase(model.row_count() - 1);
    }
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        if (i >= model.row_count())
        {
            model.push_back(rows[i]);
        }
        else if (!(*model.row_data(i) == rows[i]))
        {
            model.set_row_data(i, rows[i]);
        }
    }
}

// It has a switch of its own: it runs without being on a bar, or sees what is copied.
bool hasSwitch(const domain::PluginManifest& manifest)
{
    return manifest.hasKind(domain::PluginKind::Action) || manifest.hasKind(domain::PluginKind::Rule) ||
           manifest.permissions.seesClipboard();
}

} // namespace

std::vector<Permission> SettingsApp::permissionRows(const domain::PluginPermissions& asked) const
{
    const auto& words = m_ui->global<Words>();
    std::vector<Permission> permissions;
    for (const auto& provider : asked.providers)
    {
        const auto* info = domain::findPluginProvider(provider);
        permissions.push_back({shared(provider), words.invoke_permission(shared(provider)),
                               info != nullptr && info->sensitive});
    }
    for (const auto& action : asked.actions)
    {
        const auto* info = domain::findPluginAction(action);
        permissions.push_back(
            {shared(action), words.invoke_permission(shared(action)), info != nullptr && info->sensitive});
    }
    for (const auto& domain : asked.network)
    {
        permissions.push_back({shared("network:" + domain), words.invoke_network(shared(domain)), true});
    }
    if (asked.storage)
    {
        permissions.push_back({shared("storage"), words.invoke_permission(shared("storage")), false});
    }
    return permissions;
}

std::string SettingsApp::pluginName(std::string_view id) const
{
    std::string own(id);
    for (const auto& entry : m_plugins)
    {
        if (json::stringOr(entry, "id", "") == id)
        {
            own = json::stringOr(entry, "name", own);
        }
    }
    return text(m_ui->global<Words>().invoke_plugin_name(shared(id), shared(own)));
}

void SettingsApp::readSamples()
{
    if (std::exchange(m_samplesRead, true))
    {
        return;
    }
    std::error_code ec;
    const auto self = platform::currentExecutable();
    const fs::path folder = self ? self->parent_path() / L"plugins" / L"examples" : fs::path();
    for (const auto& entry : fs::directory_iterator(folder, ec))
    {
        if (auto manifest = plugins::readPluginManifest(entry.path()))
        {
            m_samples.push_back({entry.path(), std::move(manifest->manifest)});
        }
    }
}

void SettingsApp::refreshPlugins()
{
    call("plugin.list", Json::object(), [this](Reply reply) {
        if (!reply || !reply->is_array())
        {
            return;
        }
        m_plugins = std::move(*reply);
        showPlugins();
        widgetChoices();
        refreshSettings(); // plugins' actions
    });
}

// `entry`: as plugin.list tells of it, or of one that is not installed (only its folder).
PluginRow SettingsApp::rowOf(const Json& entry)
{
    PluginRow row{};
    const std::string id = json::stringOr(entry, "id", "");
    row.id = shared(id);
    row.installed = entry.contains("needsApproval");
    row.name = shared(json::stringOr(entry, "name", id));
    row.dev = json::boolOr(entry, "dev", false);
    const fs::path folder = folderOf(entry);
    const auto loaded = plugins::readPluginManifest(folder);
    std::string state = "broken";
    std::string reason = json::stringOr(entry, "problem", "");
    if (loaded)
    {
        const domain::PluginManifest& manifest = loaded->manifest;
        row.name = shared(manifest.name);
        row.version = shared(manifest.version.toString());
        row.description = shared(manifest.description);
        row.category = shared(manifest.category);
        std::string authors;
        for (const auto& author : manifest.authors)
        {
            authors += (authors.empty() ? "" : ", ") + author;
        }
        row.author = shared(authors);
        row.widget = manifest.widget.has_value();
        row.has_config = std::ranges::any_of(manifest.config.fields, [](const auto& field) { return !field.hidden; });
        row.can_enable = hasSwitch(manifest);
        row.on = json::boolOr(entry, "enabled", false);
        const auto permissions = permissionRows(manifest.permissions);
        row.sensitive = std::ranges::any_of(permissions, &Permission::sensitive);
        row.permissions = std::make_shared<slint::VectorModel<Permission>>(permissions);

        const bool creature = manifest.category == "creatures";
        const std::string picture = creature && manifest.preview.empty() ? "sheet.png" : manifest.preview;
        if (!picture.empty())
        {
            if (const auto file = plugins::pluginImageFile(folder, picture))
            {
                const std::string path = utf16To8Lossy(file->native());
                auto known = m_pluginPictures.find(path);
                if (known == m_pluginPictures.end())
                {
                    known = m_pluginPictures.emplace(path, slint::Image::load_from_path(shared(path))).first;
                }
                const auto size = known->second.size();
                row.pictured = size.width > 0 && (!creature || (size.width == kSheetWidth && size.height == kSheetHeight));
                row.picture = known->second;
            }
        }

        const domain::Rice* rice = edited();
        const auto bars = rice != nullptr ? settings::barsWith(*rice, id) : std::vector<std::size_t>{};
        if (!bars.empty())
        {
            const auto& words = m_ui->global<Words>();
            row.place = bars.size() == 1
                            ? words.invoke_bar_place(static_cast<int>(
                                  domain::withStyle(rice->bars[bars.front()]).position))
                            : words.invoke_plugin_state("placed");
        }
        const Json host = json::memberOr(entry, "host", Json::object());
        const std::string stopped =
            json::stringOr(entry, "disabled", host.is_object() ? json::stringOr(host, "error", "") : "");
        const std::string undrawn = json::stringOr(entry, "undrawn", "");
        reason = !stopped.empty() ? stopped : undrawn;
        state = !row.installed                                ? "new"
                : !stopped.empty()                            ? "stopped"
                : json::boolOr(entry, "needsApproval", false) ? "approve"
                : !undrawn.empty()                            ? "broken"
                : row.widget                                  ? (bars.empty() ? "ready" : "placed")
                : row.can_enable                              ? (row.on ? "on" : "off")
                                                              : "on";
        if (row.installed && !row.dev)
        {
            // (One that could update itself already did, when Ricing Manager started.)
            const auto fresh = std::ranges::find_if(
                m_samples, [&](const Sample& one) { return one.manifest.id == id; });
            row.update = fresh != m_samples.end() && manifest.version < fresh->manifest.version;
            if (row.update)
            {
                const auto asks = permissionRows(fresh->manifest.permissions);
                row.sensitive = true; // the new one is seen before the click that takes it
                row.permissions = std::make_shared<slint::VectorModel<Permission>>(asks);
            }
        }
    }
    if (!reason.empty())
    {
        row.trouble = shared(settings::pluginTrouble(reason));
    }
    row.state = shared(state);
    return row;
}

void SettingsApp::showPlugins()
{
    readSamples();
    std::vector<PluginRow> rows;
    for (const auto& entry : m_plugins)
    {
        rows.push_back(rowOf(entry));
    }
    for (const auto& sample : m_samples)
    {
        if (std::ranges::none_of(rows, [&](const PluginRow& row) { return std::string_view(row.id) == sample.manifest.id; }))
        {
            rows.push_back(rowOf(Json{{"id", sample.manifest.id}, {"folder", utf16To8Lossy(sample.folder.native())}}));
        }
    }
    const auto& api = m_ui->global<Api>();
    const auto& words = m_ui->global<Words>();
    const auto nameOf = [&](const PluginRow& row) { return text(words.invoke_plugin_name(row.id, row.name)); };
    const auto categories = domain::pluginCategories();
    const auto rank = [&](const PluginRow& row) { // the ones nobody filed: last
        return std::ranges::find(categories, std::string_view(row.category)) - categories.begin();
    };
    std::ranges::sort(rows, {}, [&](const PluginRow& row) { return std::tuple(rank(row), nameOf(row)); });

    // The categories there are, and the one that is looked at.
    std::vector<slint::SharedString> present;
    std::vector<slint::SharedString> names{words.invoke_plugin_category("all")};
    for (const PluginRow& row : rows)
    {
        const slint::SharedString key = rank(row) < std::ssize(categories) ? row.category : shared("others");
        if (std::ranges::find(present, key) == present.end())
        {
            present.push_back(key);
            names.push_back(words.invoke_plugin_category(key));
        }
    }
    const slint::SharedString category = api.get_plugin_category();
    const auto at = std::ranges::find(present, category);
    if (at == present.end() && !category.empty())
    {
        api.set_plugin_category("");
    }
    api.set_plugin_category_index(at == present.end() ? 0 : static_cast<int>(at - present.begin()) + 1);
    api.set_plugin_categories(std::make_shared<slint::VectorModel<slint::SharedString>>(present));
    api.set_plugin_category_names(std::make_shared<slint::VectorModel<slint::SharedString>>(names));
    api.set_plugin_count(static_cast<int>(rows.size()));

    // The chosen one, whatever is looked for.
    const auto chosen =
        std::ranges::find_if(rows, [&](const PluginRow& row) { return std::string_view(row.id) == m_selectedPlugin; });
    showPlugin(chosen != rows.end() ? *chosen : PluginRow{});

    const std::wstring query = utf8To16Lossy(text(api.get_plugin_query()));
    std::erase_if(rows, [&](const PluginRow& row) {
        if (at != present.end() && (rank(row) < std::ssize(categories) ? row.category : shared("others")) != *at)
        {
            return true;
        }
        const std::wstring where = utf8To16Lossy(
            nameOf(row) + " " + text(words.invoke_plugin_about(row.id, row.description)) + " " +
            text(words.invoke_plugin_category(row.category)));
        // Without minding capitals or accents.
        return !query.empty() &&
               FindNLSStringEx(LOCALE_NAME_USER_DEFAULT, FIND_FROMSTART | LINGUISTIC_IGNORECASE | LINGUISTIC_IGNOREDIACRITIC,
                               where.c_str(), static_cast<int>(where.size()), query.c_str(),
                               static_cast<int>(query.size()), nullptr, nullptr, nullptr, 0) < 0;
    });

    // Where they are: only the ones that say something else are touched.
    std::vector<std::string> texts;
    for (const PluginRow& row : rows)
    {
        texts.push_back(std::format("{}|{}|{}|{}|{}|{}|{}|{}|{}|{}", text(row.id), text(row.version), text(row.state),
                                    text(row.trouble), text(row.place), row.on, row.update, text(row.name),
                                    m_portuguese, row.permissions ? row.permissions->row_count() : 0));
    }
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        if (i >= m_pluginRows->row_count())
        {
            m_pluginRows->push_back(rows[i]);
        }
        else if (i >= m_pluginTexts.size() || m_pluginTexts[i] != texts[i])
        {
            m_pluginRows->set_row_data(i, rows[i]);
        }
    }
    while (m_pluginRows->row_count() > rows.size())
    {
        m_pluginRows->erase(m_pluginRows->row_count() - 1);
    }
    m_pluginTexts = std::move(texts);
}

std::optional<domain::PluginManifest> SettingsApp::selectedManifest() const
{
    const auto entry = std::ranges::find_if(
        m_plugins, [this](const Json& one) { return json::stringOr(one, "id", "") == m_selectedPlugin; });
    if (m_selectedPlugin.empty() || entry == m_plugins.end())
    {
        return std::nullopt;
    }
    auto loaded = plugins::readPluginManifest(folderOf(*entry));
    return loaded ? std::optional(std::move(loaded->manifest)) : std::nullopt;
}

void SettingsApp::showPlugin(const PluginRow& row)
{
    const auto& api = m_ui->global<Api>();
    const auto& words = m_ui->global<Words>();
    if (api.get_plugin().id != row.id)
    {
        ++m_cityAsked; // what was looked up was for another one
        m_cities.clear();
        api.set_cities(std::make_shared<slint::VectorModel<slint::SharedString>>());
        api.set_city_search_state(0);
    }
    api.set_plugin(row);
    const Json off = json::memberOr(m_status, "partsOff", Json::array());
    api.set_bars_off(off.is_array() && std::ranges::find(off, Json("bar")) != off.end());
    const domain::Rice* rice = edited();
    api.set_plugin_look(rice != nullptr ? shared(rice->meta.name) : slint::SharedString());

    std::vector<PluginPlace> places;
    if (rice != nullptr)
    {
        const auto shown = settings::barsWith(*rice, std::string_view(row.id));
        for (std::size_t i = 0; i < rice->bars.size(); ++i)
        {
            const domain::BarConfig bar = domain::withStyle(rice->bars[i]);
            const std::string monitor = bar.monitor.toString();
            const auto choice = std::ranges::find(m_matchChoices, monitor);
            const auto labels = api.get_match_labels();
            const auto at = static_cast<std::size_t>(choice - m_matchChoices.begin());
            places.push_back({static_cast<int>(i), static_cast<int>(bar.position),
                              choice != m_matchChoices.end() && labels && at < labels->row_count()
                                  ? *labels->row_data(at)
                                  : shared(monitor),
                              std::ranges::find(shown, i) != shown.end()});
        }
    }
    follow(*m_pluginPlaces, places);

    std::vector<ConfigField> fields;
    const auto manifest = row.installed ? selectedManifest() : std::nullopt;
    for (const auto& field : manifest ? manifest->config.fields : std::vector<domain::ConfigField>{})
    {
        if (field.hidden)
        {
            continue;
        }
        using T = domain::ConfigType;
        const std::string value = settings::settingText(
            settings::pluginSetting(rice != nullptr ? *rice : domain::Rice{}, manifest->id, field));
        // (An integer without an end to it has no place on a slider: it is typed.)
        const bool slides = field.type == T::Int && field.min && field.max && *field.max - *field.min <= 1000.0;
        const int kind = field.type == T::Int      ? (slides ? 1 : 2)
                         : field.type == T::Float  ? 2
                         : field.type == T::Bool   ? 3
                         : field.type == T::Choice ? 4
                         : field.type == T::Color  ? 5
                         : field.type == T::Place  ? 6
                                                   : 0;
        std::vector<slint::SharedString> choices;
        std::ranges::transform(field.choices, std::back_inserter(choices),
                               [&](const auto& choice) { return words.invoke_plugin_choice(shared(choice)); });
        const auto chosen = std::ranges::find(field.choices, value);
        fields.push_back({shared(field.key), shared(field.label), kind, shared(value),
                          std::make_shared<slint::VectorModel<slint::SharedString>>(std::move(choices)),
                          chosen == field.choices.end() ? -1 : static_cast<int>(chosen - field.choices.begin()),
                          shared(field.description), static_cast<int>(field.min.value_or(0.0)),
                          static_cast<int>(field.max.value_or(0.0))});
    }
    follow(*m_pluginFields, fields);
    api.set_refreshed(api.get_refreshed() + 1); // the controls show these again
}

void SettingsApp::openPlugins()
{
    const std::string current = json::stringOr(json::memberOr(m_status, "rice", Json::object()), "current", "");
    std::error_code ec;
    if (!m_edit && !m_preparingEdit && !current.empty() && fs::exists(fs::path(utf8To16Lossy(current)) / L"rice.toml", ec))
    {
        startEditing(fs::path(utf8To16Lossy(current)), std::nullopt); // (it reads the plugins, too)
        return;
    }
    refreshPlugins();
}

void SettingsApp::withLook(std::function<void()> then)
{
    if (m_edit)
    {
        then();
        return;
    }
    m_afterEdit = std::move(then);
    ensureEditing(Page::Plugins);
}

void SettingsApp::addPlugin(const std::string& id)
{
    const auto sample = std::ranges::find_if(m_samples, [&](const Sample& one) { return one.manifest.id == id; });
    if (sample == m_samples.end())
    {
        return;
    }
    const bool updates = std::ranges::any_of(
        m_plugins, [&](const Json& entry) { return json::stringOr(entry, "id", "") == id; });
    const bool widget = sample->manifest.widget.has_value();
    const bool acts = hasSwitch(sample->manifest) && !widget;
    // Something only the person can say: a city, whether what is copied is kept.
    const bool asks = sample->manifest.permissions.seesClipboard() ||
                      std::ranges::any_of(sample->manifest.config.fields, [](const auto& field) {
                          return field.type == domain::ConfigType::Place;
                      });
    // What it uses was on the page, and it is ours: the click is the approval.
    call(
        "plugin.install", Json{{"path", utf16To8Lossy(sample->folder.native())}, {"approve", true}},
        [this, id, updates, widget, acts, asks](Reply reply) {
            if (!reply)
            {
                failed(reply.error());
                refreshPlugins();
                return;
            }
            if (!updates)
            {
                m_plugins.push_back(*reply); // what it is, until the list is read again
            }
            if (updates || (!widget && !acts))
            {
                notice(NoticeKind::Installed, pluginName(id));
                refreshPlugins();
            }
            else if (acts)
            {
                m_ui->global<Api>().invoke_plugin_enable(shared(id), true);
            }
            else
            {
                withLook([this, id, asks] {
                    const std::size_t bars = edited()->bars.size();
                    if (asks || bars != 1)
                    {
                        m_selectedPlugin = id; // the rest is said there
                    }
                    if (bars == 1)
                    {
                        putPlugin(id, 0, true);
                    }
                    refreshPlugins();
                });
            }
        },
        true);
}

void SettingsApp::putPlugin(const std::string& id, std::size_t bar, bool on)
{
    domain::Rice* rice = edited();
    if (rice == nullptr)
    {
        return;
    }
    if (!on)
    {
        settings::takeOffBar(*rice, id, bar);
    }
    else if (!settings::putOnBar(*rice, id, bar))
    {
        refused("bar-full");
        showPlugins();
        return;
    }
    saveEdited();
    showPlugins();
}

void SettingsApp::dropPlugin(const std::string& id)
{
    if (domain::Rice* rice = edited())
    {
        const auto shown = settings::barsWith(*rice, id);
        const auto asked = std::erase_if(rice->pluginRequirements, [&](const auto& one) { return one.id == id; });
        const auto set = std::erase_if(rice->pluginSettings, [&](const auto& one) { return one.id == id; });
        for (const std::size_t bar : shown)
        {
            settings::takeOffBar(*rice, id, bar);
        }
        if (!shown.empty() || asked != 0 || set != 0)
        {
            saveEdited();
        }
    }
    if (m_selectedPlugin == id)
    {
        m_selectedPlugin.clear();
    }
    refreshPlugins();
}

void SettingsApp::configPlugin(const std::string& key, domain::Value value)
{
    withLook([this, id = m_selectedPlugin, key, value = std::move(value)] {
        settings::setPluginSetting(*edited(), id, key, value);
        saveEdited(false);
        showPlugins();
    });
}

std::string SettingsApp::pluginColor(std::string_view key) const
{
    for (std::size_t i = 0; i < m_pluginFields->row_count(); ++i)
    {
        if (const auto field = *m_pluginFields->row_data(i); std::string_view(field.key) == key)
        {
            return text(field.value);
        }
    }
    return {};
}

void SettingsApp::bindPlugins()
{
    const auto& api = m_ui->global<Api>();
    api.set_plugins(m_pluginRows);
    api.set_plugin_places(m_pluginPlaces);
    api.set_plugin_config(m_pluginFields);
    api.on_plugins_refresh([this] { refreshPlugins(); });
    api.on_plugins_sought([this] { showPlugins(); });
    api.on_plugin_selected([this](const slint::SharedString& id) {
        m_selectedPlugin = text(id);
        showPlugins();
    });
    api.on_plugin_add([this](const slint::SharedString& id) { addPlugin(text(id)); });

    // From outside: installed unapproved; its page then shows what it asks for.
    const auto install = [this](const fs::path& source) {
        call(
            "plugin.install", Json{{"path", utf16To8Lossy(source.native())}, {"approve", false}},
            [this](Reply reply) {
                if (!reply)
                {
                    failed(reply.error());
                    return;
                }
                m_selectedPlugin = json::stringOr(*reply, "id", "");
                notice(NoticeKind::Installed, json::stringOr(*reply, "name", m_selectedPlugin));
                refreshPlugins();
            },
            true);
    };
    api.on_plugin_install([this, install] {
        if (const auto folder = pickFolder(window()))
        {
            install(*folder);
        }
    });
    api.on_plugin_install_file([this, install] {
        if (const auto file = pickFile(window(), {{L"Plugins", L"*.rmwp"}}))
        {
            install(*file);
        }
    });
    api.on_plugin_approve([this](const slint::SharedString& id) {
        const std::string plugin = text(id);
        // What the page shows is what is approved: the core refuses when plugin.toml asks for more now (it
        // changed since the list was read).
        const auto entry = std::ranges::find_if(
            m_plugins, [&](const Json& one) { return json::stringOr(one, "id", "") == plugin; });
        if (entry == m_plugins.end() ||
            !plugins::permissionsFromJson(json::memberOr(*entry, "permissions", Json::object())))
        {
            refused("permissions-unreadable");
            refreshPlugins();
            return;
        }
        const Json shown = json::memberOr(*entry, "permissions", Json::object());
        // NOLINTNEXTLINE(bugprone-exception-escape): runs from Slint's event loop, like any callback
        call("plugin.approve", Json{{"id", plugin}, {"permissions", shown}}, [this, plugin](Reply reply) {
            if (!reply)
            {
                failed(reply.error());
            }
            else
            {
                notice(NoticeKind::Approved, pluginName(plugin));
            }
            refreshPlugins();
        });
    });
    api.on_plugin_enable([this](const slint::SharedString& id, bool on) {
        call(on ? "plugin.enable" : "plugin.disable", Json{{"id", text(id)}}, [this](Reply reply) {
            if (!reply)
            {
                failed(reply.error());
            }
            refreshPlugins();
        });
    });
    api.on_plugin_retry([this](const slint::SharedString& id) {
        call(
            "plugin.retry", Json{{"id", text(id)}},
            [this](Reply reply) {
                if (!reply)
                {
                    failed(reply.error());
                }
                refreshPlugins();
                // It starts a moment later: what it says then is what counts.
                slint::Timer::single_shot(1500ms, [this] { refreshPlugins(); });
            },
            true);
    });
    api.on_plugin_put([this](int bar, bool on) {
        withLook([this, id = m_selectedPlugin, bar, on] { putPlugin(id, static_cast<std::size_t>(std::max(bar, 0)), on); });
    });
    api.on_plugin_new_bar([this] {
        withLook([this, id = m_selectedPlugin] {
            if (edited()->bars.empty())
            {
                m_ui->global<Api>().invoke_bar_add();
            }
            putPlugin(id, 0, true);
        });
    });
    api.on_bars_on([this] {
        switchPart("bar", true);
        m_ui->global<Api>().set_bars_off(false);
    });
    api.on_plugin_config_edited([this](const slint::SharedString& key, const slint::SharedString& value) {
        const auto manifest = selectedManifest();
        const auto* field = manifest ? manifest->config.find(text(key)) : nullptr;
        if (field == nullptr)
        {
            return;
        }
        std::string typed = text(value);
        if (field->type == domain::ConfigType::Choice && typed.starts_with('#')) // which one, by its place
        {
            const auto at = static_cast<std::size_t>(std::max(std::atoi(typed.c_str() + 1), 0));
            typed = at < field->choices.size() ? field->choices[at] : std::string();
        }
        auto parsed = settings::settingFrom(*field, typed);
        if (!parsed)
        {
            refused("value");
            showPlugins(); // the box shows the value the look has again
            return;
        }
        configPlugin(field->key, std::move(*parsed));
    });
    api.on_city_search([this](const slint::SharedString& name) {
        const std::string wanted(utf8Prefix(text(name), kCityMaxBytes));
        const auto& page = m_ui->global<Api>();
        page.set_cities(std::make_shared<slint::VectorModel<slint::SharedString>>());
        if (wanted.find_first_not_of(' ') == std::string::npos)
        {
            page.set_city_search_state(0);
            return;
        }
        page.set_city_search_state(1);
        barapp::searchPlaces(wanted, m_portuguese,
                             [this, asked = ++m_cityAsked](std::vector<barapp::WeatherPlace> found, bool reached) {
                                 if (asked != m_cityAsked)
                                 {
                                     return; // another search, or another plugin, since
                                 }
                                 std::vector<slint::SharedString> names;
                                 for (const auto& place : found)
                                 {
                                     names.push_back(shared(place.name));
                                 }
                                 const auto& page = m_ui->global<Api>();
                                 page.set_city_search_state(!names.empty() ? 2 : reached ? 3 : 4);
                                 page.set_cities(
                                     std::make_shared<slint::VectorModel<slint::SharedString>>(std::move(names)));
                                 m_cities = std::move(found);
                             });
    });
    api.on_city_chosen([this](const slint::SharedString& key, int index) {
        if (index < 0 || std::cmp_greater_equal(index, m_cities.size()))
        {
            return;
        }
        const barapp::WeatherPlace place = m_cities[static_cast<std::size_t>(index)];
        ++m_cityAsked;
        m_cities.clear();
        const auto& page = m_ui->global<Api>();
        page.set_cities(std::make_shared<slint::VectorModel<slint::SharedString>>());
        page.set_city_search_state(0);
        // Two decimals, a kilometer or so: where exactly is nobody's business.
        const auto rough = [](double degrees) { return std::round(degrees * 100.0) / 100.0; };
        configPlugin(text(key), domain::Value{domain::Value::Table{{"latitude", domain::Value{rough(place.latitude)}},
                                                                   {"longitude", domain::Value{rough(place.longitude)}},
                                                                   {"name", domain::Value{place.name}}}});
    });
}

} // namespace rmw::settingsapp
