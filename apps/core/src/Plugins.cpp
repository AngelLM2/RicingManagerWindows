#include "Plugins.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/domain/Rice.hpp"
#include "rmw/domain/Identifiers.hpp"
#include "rmw/domain/PathRules.hpp"
#include "rmw/json/Value.hpp"
#include "rmw/platform/FileSystem.hpp"
#include "rmw/plugins/PluginFiles.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <format>
#include <system_error>

namespace rmw::core
{
namespace
{

using json::Json;

constexpr std::string_view kDevMeta = "plugin_dev";           // ["<folder>", ...]
constexpr std::string_view kApprovedMeta = "plugin_approved"; // {"<id>": permissions}
constexpr std::string_view kEnabledMeta = "plugin_enabled";   // ["<id>", ...]
constexpr std::string_view kDisabledMeta = "plugin_disabled"; // {"<id>": "<why>"}
constexpr std::string_view kRiceMeta = "rice_plugins";        // {"required": [...], "settings": {...}}
constexpr std::string_view kOursMeta = "plugin_ours"; // {"<id>": hash}: as the app itself last installed them

// What the plugins that came with the app said, in every version up to 3.3 (plugins::folderHash): until then
// nothing was written down of how they had been installed.
struct Shipped
{
    std::string_view id;
    std::string_view hash;
};
constexpr auto kShipped = std::to_array<Shipped>({
    {"io.github.angellm2.battery",
     "0b82a70892d20c64c748d652777a133e5b0901bf13376498a1eb3781c94c583c"},
    {"io.github.angellm2.battery",
     "198c132892c05efc143575d24f720a682826c54048a29129b201a7fb27cffe92"},
    {"io.github.angellm2.clock",
     "102b89c50c21c71142caab832c85fd4b789693b2c94b17d421c4cf82cf969e01"},
    {"io.github.angellm2.clock",
     "7e60a1585b5d1f472ba66f33a1d1545ff8d9cc73684907382b173bb3cf33d85f"},
    {"io.github.angellm2.cpu-graph",
     "279dcdd274e99fadd245079b1a11eb91c701e9523fd97cf99d2bb207bbdda751"},
    {"io.github.angellm2.cpu-graph",
     "e045faa6b1e9871946a8dc4d05b5f6fc0a012c5bd0ab2091d9fbc6a7b1175088"},
    {"io.github.angellm2.focus-mode",
     "48f08c99e37553274b7010fe370e2e1f163c76d8e057e4b1dc44fd59d1fc9543"},
    {"io.github.angellm2.mini-tray",
     "bfc0002f41b9564a0acc2b68e3fa7270de1d2ce67238130fb3ab06df0b41e1e5"},
    {"io.github.angellm2.now-playing",
     "1b20ce24ac6f2e68e64bb7a545db69d1621a14b2e7fb4268527da91376f86648"},
    {"io.github.angellm2.now-playing",
     "44d4c97422b73dc832257847265a0eb8d3cd9f605d267703594e409d155a40ab"},
    {"io.github.angellm2.now-playing",
     "45cdf291689fcfad589b802c6e70e52ac082f0b3e8f3b9314cff0777ca6f1053"},
    {"io.github.angellm2.weather",
     "789d04892332ef16483eed0256f432d8fc5d6764b140400f1235a7564c7b4c09"},
    {"io.github.angellm2.weather",
     "c99e0720d3b0571d55217e4ec93dcf4dc9c70e54f8bf3ce188245147106682c9"},
    {"io.github.angellm2.window-list",
     "c21361b3e722aa652ae5ead5dd614ef30daafb91835135a30b637634d0f3edec"},
    {"io.github.angellm2.window-list",
     "dcb6115ec461c0390c90934255e9b29b8a227b3b9b51ad30b63f1a891002203a"},
    {"io.github.angellm2.window-list",
     "fc9ecaac045f0eaf4fbea98477408ff31f302a522fa3fd70ff2023ee29e2a138"},
});

constexpr std::size_t kMaxDevFolders = 32;
constexpr std::uint64_t kInstallMaxBytes = 64ull << 20;
constexpr std::size_t kInstallMaxFiles = limits::kPackageMaxEntries;

std::string text(const std::filesystem::path& path)
{
    return utf16To8Lossy(path.native());
}

Result<std::string> readText(const std::filesystem::path& file, std::uint64_t maxBytes)
{
    auto bytes = platform::readFileLimited(file, maxBytes);
    if (!bytes)
    {
        return std::unexpected(std::move(bytes.error()));
    }
    return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
}

// The list without the items `drop` picks (nlohmann's arrays have no erase_if).
template <class Drop>
Json without(const Json& list, Drop drop)
{
    Json kept = Json::array();
    for (const auto& item : list)
    {
        if (!drop(item))
        {
            kept.push_back(item);
        }
    }
    return kept;
}

bool isText(const Json& item, std::string_view value)
{
    return item.is_string() && item.get<std::string>() == value;
}

// Windows' accent color (DWM keeps it as ABGR), for "palette.accent" when the rice sets none.
std::string systemAccent()
{
    DWORD value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, LR"(Software\Microsoft\Windows\DWM)", L"AccentColor",
                     RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
    {
        return "#0078d4";
    }
    return std::format("#{:02x}{:02x}{:02x}", value & 0xFFU, (value >> 8U) & 0xFFU, (value >> 16U) & 0xFFU);
}

// "palette.<name>" in a color setting becomes the rice's color: a plugin gets colors it can show.
void resolveColors(const domain::ConfigSchema& schema, domain::Value& config, const RicePlugins& rice)
{
    auto* members = std::get_if<domain::Value::Table>(&config.data);
    if (members == nullptr)
    {
        return;
    }
    constexpr std::string_view kPrefix = "palette.";
    for (auto& member : *members)
    {
        const auto* field = schema.find(member.key);
        auto* text = std::get_if<std::string>(&member.value.data);
        if (field == nullptr || field->type != domain::ConfigType::Color || text == nullptr ||
            !text->starts_with(kPrefix))
        {
            continue;
        }
        const std::string name = text->substr(kPrefix.size());
        const auto found = std::ranges::find(rice.palette, name, &std::pair<std::string, std::string>::first);
        if (found != rice.palette.end())
        {
            *text = found->second;
        }
        else if (name == "accent")
        {
            *text = rice.accent.empty() ? systemAccent() : rice.accent;
        }
        else
        {
            const auto* fallback = std::get_if<std::string>(&field->defaultValue.data);
            *text = fallback != nullptr && !fallback->starts_with(kPrefix) ? *fallback : systemAccent();
        }
    }
}

// A link, a junction or any other reparse point: never followed while copying a plugin.
bool isReparsePoint(const std::filesystem::path& path)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

bool contains(const Json& list, std::string_view value)
{
    return list.is_array() && std::ranges::any_of(list, [&](const Json& item) {
               return item.is_string() && item.get<std::string>() == value;
           });
}

} // namespace

RicePlugins RicePlugins::of(const domain::Rice& rice)
{
    RicePlugins plugins;
    for (const auto& requirement : rice.pluginRequirements)
    {
        plugins.required.push_back(requirement.id);
    }
    for (const auto& settings : rice.pluginSettings)
    {
        plugins.settings.emplace_back(settings.id, settings.config);
    }
    for (const auto& entry : rice.palette)
    {
        plugins.palette.emplace_back(entry.name, entry.color.toHex());
    }
    if (rice.appearance && rice.appearance->accent)
    {
        plugins.accent = rice.appearance->accent->toHex();
    }
    return plugins;
}

const domain::Value* RicePlugins::settingsOf(std::string_view id) const noexcept
{
    for (const auto& [plugin, value] : settings)
    {
        if (plugin == id)
        {
            return &value;
        }
    }
    return nullptr;
}

bool PluginEntry::needsApproval() const
{
    if (!manifest)
    {
        return false;
    }
    const auto& asked = manifest->permissions;
    const bool asksNothing =
        asked.providers.empty() && asked.actions.empty() && asked.network.empty() && !asked.storage;
    return !asksNothing && (!approved || !asked.isWithin(*approved));
}

Json PluginEntry::toJson() const
{
    Json entry{{"id", id},
               {"folder", text(folder)},
               {"dev", dev},
               {"enabled", enabled},
               {"needsApproval", needsApproval()}};
    if (!disabled.empty())
    {
        entry["disabled"] = disabled;
    }
    if (!problem.empty())
    {
        entry["problem"] = problem;
    }
    if (manifest)
    {
        Json kinds = Json::array();
        for (const auto kind : manifest->kinds)
        {
            kinds.push_back(domain::toString(kind));
        }
        Json actions = Json::array();
        for (const auto& action : manifest->actions)
        {
            actions.push_back({{"name", std::format("{}:{}", id, action.name)}, {"label", action.label}});
        }
        Json tweaks = Json::array();
        for (const auto& tweak : manifest->tweaks)
        {
            tweaks.push_back({{"key", tweak.key}, {"value", tweak.value}});
        }
        entry["name"] = manifest->name;
        entry["version"] = manifest->version.toString();
        entry["kinds"] = std::move(kinds);
        entry["permissions"] = plugins::permissionsToJson(manifest->permissions);
        entry["sensitive"] = manifest->permissions.hasSensitive();
        entry["actions"] = std::move(actions);
        entry["tweaks"] = std::move(tweaks);
        entry["description"] = manifest->description;
    }
    return entry;
}

PluginManager::PluginManager(std::filesystem::path dataDirectory, engine::StateDb& state)
    : m_data(std::move(dataDirectory))
    , m_state(state)
{
}

Json PluginManager::metaJson(std::string_view key, Json fallback)
{
    auto stored = m_state.meta(key);
    if (!stored || !*stored)
    {
        return fallback;
    }
    auto parsed = json::parse(**stored);
    return parsed && parsed->type() == fallback.type() ? std::move(*parsed) : fallback;
}

void PluginManager::setMetaJson(std::string_view key, const Json& value)
{
    const std::string dumped = json::dump(value);
    if (auto saved = m_state.setMeta(key, dumped); !saved)
    {
        log::warn("plugins: cannot save {}: {}", key, saved.error().toString());
    }
}

PluginEntry PluginManager::read(const std::filesystem::path& folder, bool dev)
{
    PluginEntry entry;
    entry.folder = folder;
    entry.dev = dev;
    entry.id = text(folder.filename());
    auto manifestText = readText(folder / L"plugin.toml", limits::kManifestMaxBytes);
    if (!manifestText)
    {
        entry.problem = manifestText.error().message();
        return entry;
    }
    domain::Diagnostics diagnostics;
    auto manifest = domain::parsePluginManifest(*manifestText, diagnostics, {});
    if (!manifest)
    {
        entry.problem = manifest.error().message();
        return entry;
    }
    entry.id = manifest->id;
    entry.manifest = std::move(*manifest);
    const Json approved = metaJson(kApprovedMeta, Json::object());
    if (const auto found = approved.find(entry.id); found != approved.end())
    {
        if (auto permissions = plugins::permissionsFromJson(*found))
        {
            entry.approved = std::move(*permissions);
        }
    }
    entry.enabled = contains(metaJson(kEnabledMeta, Json::array()), entry.id);
    entry.disabled = json::stringOr(metaJson(kDisabledMeta, Json::object()), entry.id, "");
    if (!dev)
    {
        entry.stamp = plugins::folderStamp(folder);
    }
    return entry;
}

std::vector<PluginEntry> PluginManager::listLocked()
{
    std::vector<PluginEntry> entries;
    for (const auto& folder : metaJson(kDevMeta, Json::array()))
    {
        if (!folder.is_string())
        {
            continue;
        }
        auto wide = utf8To16(folder.get<std::string>());
        if (!wide)
        {
            continue;
        }
        auto entry = read(std::filesystem::path(std::move(*wide)), true);
        if (std::ranges::none_of(entries, [&](const PluginEntry& other) { return other.id == entry.id; }))
        {
            entries.push_back(std::move(entry));
        }
    }
    std::error_code ec;
    for (const auto& item : std::filesystem::directory_iterator(installedFolder(), ec))
    {
        const std::string name = text(item.path().filename());
        if (!item.is_directory(ec) || !domain::isValidPackageId(name))
        {
            continue; // our own folders (".old", ".new") and anything else
        }
        auto entry = read(item.path(), false);
        // A plugin being written wins over the installed copy of the same id.
        if (std::ranges::none_of(entries, [&](const PluginEntry& other) { return other.id == entry.id; }))
        {
            entries.push_back(std::move(entry));
        }
    }
    std::ranges::sort(entries, {}, &PluginEntry::id);
    return entries;
}

std::vector<PluginEntry> PluginManager::list()
{
    const std::scoped_lock lock(m_mutex);
    return listLocked();
}

std::optional<PluginEntry> PluginManager::find(std::string_view id)
{
    const std::scoped_lock lock(m_mutex);
    for (auto& entry : listLocked())
    {
        if (entry.id == id)
        {
            return std::move(entry);
        }
    }
    return std::nullopt;
}

Result<PluginEntry> PluginManager::approve(std::string_view id, const std::optional<domain::PluginPermissions>& shown)
{
    const std::scoped_lock lock(m_mutex);
    auto entry = find(id);
    if (!entry)
    {
        return fail(ErrorCode::NotFound, std::format("plugin '{}' is not installed", id));
    }
    if (!entry->manifest)
    {
        return fail(ErrorCode::InvalidData, std::format("{}: {}", id, entry->problem));
    }
    if (shown && !entry->manifest->permissions.isWithin(*shown))
    {
        return fail(ErrorCode::InvalidArgument,
                    std::format("{} asks for more than was shown (its plugin.toml changed): look again", id));
    }
    Json approved = metaJson(kApprovedMeta, Json::object());
    approved[std::string(id)] = plugins::permissionsToJson(entry->manifest->permissions);
    setMetaJson(kApprovedMeta, approved);
    log::info("plugins: {} approved", id);
    return *find(id);
}

Result<PluginEntry> PluginManager::setEnabled(std::string_view id, bool enabled)
{
    const std::scoped_lock lock(m_mutex);
    if (!find(id))
    {
        return fail(ErrorCode::NotFound, std::format("plugin '{}' is not installed", id));
    }
    Json list =
        without(metaJson(kEnabledMeta, Json::array()), [&](const Json& item) { return isText(item, id); });
    if (enabled)
    {
        list.push_back(std::string(id));
    }
    setMetaJson(kEnabledMeta, list);
    Json disabled = metaJson(kDisabledMeta, Json::object());
    disabled.erase(std::string(id));
    setMetaJson(kDisabledMeta, disabled);
    log::info("plugins: {} {}", id, enabled ? "on" : "off");
    return *find(id);
}

void PluginManager::disable(std::string_view id, std::string reason)
{
    const std::scoped_lock lock(m_mutex);
    Json disabled = metaJson(kDisabledMeta, Json::object());
    disabled[std::string(id)] = reason;
    setMetaJson(kDisabledMeta, disabled);
    log::warn("plugins: {} stopped: {}", id, reason);
}

Result<PluginEntry> PluginManager::retry(std::string_view id)
{
    const std::scoped_lock lock(m_mutex);
    auto entry = find(id);
    if (!entry)
    {
        return fail(ErrorCode::NotFound, std::format("plugin '{}' is not installed", id));
    }
    Json disabled = metaJson(kDisabledMeta, Json::object());
    disabled.erase(std::string(id));
    setMetaJson(kDisabledMeta, disabled);
    entry->disabled.clear();
    log::info("plugins: {} tries again", id);
    return std::move(*entry);
}

void PluginManager::setLanguage(std::string language)
{
    const std::scoped_lock lock(m_mutex);
    m_language = std::move(language);
}

// The plugins that are no longer with the app (domain::insteadOfPlugin): the looks go on without them, and what we had
// installed ourselves goes away. One the person changed is theirs, and stays.
void PluginManager::retireOld(const std::filesystem::path& bundled)
{
    bool creature = false;
    for (const PluginEntry& entry : listLocked())
    {
        const std::string_view instead = domain::insteadOfPlugin(entry.id);
        if (instead.empty() || entry.dev)
        {
            continue;
        }
        creature = creature || instead == domain::kCreaturePlugin;
        const auto hash = plugins::folderHash(entry.folder);
        if (!hash || (json::stringOr(metaJson(kOursMeta, Json::object()), entry.id, "") != *hash &&
                      std::ranges::none_of(kShipped, [&](const Shipped& one) { return one.id == entry.id && one.hash == *hash; })))
        {
            log::info("plugins: {} was changed by hand: it stays", entry.id);
            continue;
        }
        if (auto gone = remove(entry.id); !gone)
        {
            log::warn("plugins: {}", gone.error().toString());
        }
    }
    // Who had one of the four creatures has the one they are now. (It asks for nothing but to remember which.)
    if (creature && !find(domain::kCreaturePlugin))
    {
        if (auto one = install(bundled / L"creature"); !one)
        {
            log::warn("plugins: the creature: {}", one.error().toString());
        }
        else if (auto allowed = approve(domain::kCreaturePlugin, std::nullopt); !allowed)
        {
            log::warn("plugins: the creature: {}", allowed.error().toString());
        }
    }
}

void PluginManager::updateBundled(const std::filesystem::path& bundled)
{
    const std::scoped_lock lock(m_mutex);
    std::error_code ec;
    if (std::filesystem::is_directory(bundled / L"creature", ec))
    {
        retireOld(bundled);
    }
    for (const auto& item : std::filesystem::directory_iterator(bundled, ec))
    {
        const PluginEntry fresh = read(item.path(), false);
        const auto installed = fresh.manifest ? find(fresh.id) : std::nullopt;
        if (!installed || installed->dev || !installed->manifest ||
            installed->manifest->version >= fresh.manifest->version)
        {
            continue;
        }
        // (`fresh` has the approval of the same id: what the installed one was allowed.)
        if (fresh.needsApproval())
        {
            log::info("plugins: {} {} asks for more than {}: offered in the window", fresh.id,
                      fresh.manifest->version.toString(), installed->manifest->version.toString());
            continue;
        }
        const auto hash = plugins::folderHash(installed->folder);
        const bool ours =
            hash && (json::stringOr(metaJson(kOursMeta, Json::object()), fresh.id, "") == *hash ||
                     std::ranges::any_of(kShipped, [&](const Shipped& one) {
                         return one.id == fresh.id && one.hash == *hash;
                     }));
        if (!ours)
        {
            log::info("plugins: {} was changed by hand: its new version is offered in the window", fresh.id);
            continue;
        }
        if (auto updated = install(item.path()); !updated)
        {
            log::warn("plugins: {} stays as it was: {}", fresh.id, updated.error().toString());
        }
    }
}

Result<PluginEntry> PluginManager::addDev(const std::filesystem::path& folder)
{
    const std::scoped_lock lock(m_mutex);
    std::error_code ec;
    const auto absolute = std::filesystem::absolute(folder, ec);
    if (ec || !std::filesystem::is_directory(absolute, ec))
    {
        return fail(ErrorCode::NotFound, std::format("'{}' is not a folder", text(folder)));
    }
    auto entry = read(absolute, true);
    if (!entry.manifest)
    {
        return fail(ErrorCode::InvalidData, std::format("plugin.toml: {}", entry.problem));
    }
    Json list = without(metaJson(kDevMeta, Json::array()), [&](const Json& item) {
        if (!item.is_string())
        {
            return true;
        }
        auto wide = utf8To16(item.get<std::string>());
        return !wide || read(std::filesystem::path(*wide), true).id == entry.id; // one folder per id
    });
    if (list.size() >= kMaxDevFolders)
    {
        return fail(ErrorCode::LimitExceeded, "too many plugins in development");
    }
    list.push_back(text(absolute));
    setMetaJson(kDevMeta, list);
    log::info("plugins: {} runs from {} (development)", entry.id, text(absolute));
    return *find(entry.id);
}

Result<void> PluginManager::removeDev(std::string_view id)
{
    const std::scoped_lock lock(m_mutex);
    const Json stored = metaJson(kDevMeta, Json::array());
    const Json list = without(stored, [&](const Json& item) {
        if (!item.is_string())
        {
            return true;
        }
        auto wide = utf8To16(item.get<std::string>());
        return !wide || read(std::filesystem::path(*wide), true).id == id;
    });
    if (list.size() == stored.size())
    {
        return fail(ErrorCode::NotFound, std::format("'{}' is not in development", id));
    }
    setMetaJson(kDevMeta, list);
    return {};
}

Result<PluginEntry> PluginManager::install(const std::filesystem::path& source)
{
    const std::scoped_lock lock(m_mutex);
    auto incoming = read(source, false);
    if (!incoming.manifest)
    {
        return fail(ErrorCode::InvalidData, std::format("plugin.toml: {}", incoming.problem));
    }
    const std::string id = incoming.id;
    const auto target = installedFolder() / std::filesystem::path(utf8To16Lossy(id));
    const auto staging = installedFolder() / std::filesystem::path(utf8To16Lossy(id + ".new"));
    std::error_code ec;
    std::filesystem::remove_all(staging, ec);
    std::filesystem::create_directories(staging, ec);
    if (ec)
    {
        return fail(ErrorCode::Io, std::format("cannot create {}: {}", text(staging), ec.message()));
    }
    // Every file: a safe relative name, a regular file (no links), within the limits.
    std::size_t files = 0;
    std::uint64_t total = 0;
    auto root = platform::finalPath(source);
    if (!root)
    {
        return std::unexpected(std::move(root.error()));
    }
    for (auto it = std::filesystem::recursive_directory_iterator(*root, ec); !ec && it != decltype(it){};
         it.increment(ec))
    {
        if (isReparsePoint(it->path()))
        {
            std::filesystem::remove_all(staging, ec);
            return fail(ErrorCode::AccessDenied,
                        std::format("{}: links and junctions are not allowed in a plugin", text(it->path())));
        }
        const auto relative = std::filesystem::relative(it->path(), *root, ec);
        auto valid = domain::validatePackagePath(utf16To8Lossy(relative.generic_wstring()));
        if (!valid)
        {
            std::filesystem::remove_all(staging, ec);
            return fail(ErrorCode::InvalidData,
                        std::format("{}: {}", text(relative), valid.error().message()));
        }
        const auto destination = staging / relative;
        if (it->is_directory(ec))
        {
            std::filesystem::create_directories(destination, ec);
            continue;
        }
        if (++files > kInstallMaxFiles)
        {
            std::filesystem::remove_all(staging, ec);
            return fail(ErrorCode::LimitExceeded, std::format("more than {} files", kInstallMaxFiles));
        }
        std::filesystem::create_directories(destination.parent_path(), ec);
        auto copied = platform::copyHashed(it->path(), destination, kInstallMaxBytes - total);
        if (!copied)
        {
            std::filesystem::remove_all(staging, ec);
            return std::unexpected(std::move(copied.error()).withContext(text(relative)));
        }
        total += copied->bytes;
    }
    if (ec)
    {
        std::filesystem::remove_all(staging, ec);
        return fail(ErrorCode::Io, std::format("reading {}: {}", text(source), ec.message()));
    }
    const auto old = installedFolder() / std::filesystem::path(utf8To16Lossy(id + ".old"));
    std::filesystem::remove_all(old, ec);
    if (std::filesystem::exists(target, ec))
    {
        std::filesystem::rename(target, old, ec);
    }
    std::filesystem::rename(staging, target, ec);
    if (ec)
    {
        return fail(ErrorCode::Io, std::format("cannot put {} in place: {}", id, ec.message()));
    }
    std::filesystem::remove_all(old, ec);
    // How it is now: from another hash on, somebody changed it.
    Json ours = metaJson(kOursMeta, Json::object());
    ours[id] = plugins::folderHash(target).value_or("");
    setMetaJson(kOursMeta, ours);
    log::info("plugins: {} installed ({} files)", id, files);
    return *find(id);
}

Result<void> PluginManager::remove(std::string_view id)
{
    const std::scoped_lock lock(m_mutex);
    if (!domain::isValidPackageId(id))
    {
        return fail(ErrorCode::InvalidArgument, "invalid plugin id");
    }
    const auto target = installedFolder() / std::filesystem::path(utf8To16Lossy(id));
    std::error_code ec;
    if (!std::filesystem::is_directory(target, ec))
    {
        return fail(ErrorCode::NotFound, std::format("plugin '{}' is not installed", id));
    }
    std::filesystem::remove_all(target, ec);
    if (ec)
    {
        return fail(ErrorCode::Io, std::format("cannot remove {}: {}", id, ec.message()));
    }
    for (const auto key : {kApprovedMeta, kDisabledMeta, kOursMeta})
    {
        Json object = metaJson(key, Json::object());
        object.erase(std::string(id));
        setMetaJson(key, object);
    }
    setMetaJson(kEnabledMeta, without(metaJson(kEnabledMeta, Json::array()),
                                      [&](const Json& item) { return isText(item, id); }));
    std::filesystem::remove(m_data / L"plugin-data" / (utf8To16Lossy(id) + L".json"), ec);
    log::info("plugins: {} removed", id);
    return {};
}

void PluginManager::setRicePlugins(RicePlugins rice)
{
    const std::scoped_lock lock(m_mutex);
    Json settings = Json::object();
    for (const auto& [id, value] : rice.settings)
    {
        settings[id] = json::fromValue(value);
    }
    Json palette = Json::object();
    for (const auto& [name, color] : rice.palette)
    {
        palette[name] = color;
    }
    setMetaJson(kRiceMeta, Json{{"required", rice.required},
                                {"settings", std::move(settings)},
                                {"palette", std::move(palette)},
                                {"accent", rice.accent}});
}

RicePlugins PluginManager::ricePlugins()
{
    const std::scoped_lock lock(m_mutex);
    const Json stored = metaJson(kRiceMeta, Json::object());
    RicePlugins rice;
    for (const auto& id : json::memberOr(stored, "required", Json::array()))
    {
        if (id.is_string() && domain::isValidPackageId(id.get<std::string>()))
        {
            rice.required.push_back(id.get<std::string>());
        }
    }
    const Json settings = json::memberOr(stored, "settings", Json::object());
    if (settings.is_object())
    {
        for (const auto& [id, value] : settings.items())
        {
            if (auto converted = json::toValue(value))
            {
                rice.settings.emplace_back(id, std::move(*converted));
            }
        }
    }
    const Json palette = json::memberOr(stored, "palette", Json::object());
    if (palette.is_object())
    {
        for (const auto& [name, color] : palette.items())
        {
            if (color.is_string() && domain::Color::parse(color.get<std::string>()))
            {
                rice.palette.emplace_back(name, color.get<std::string>());
            }
        }
    }
    if (const std::string accent = json::stringOr(stored, "accent", ""); domain::Color::parse(accent))
    {
        rice.accent = accent;
    }
    return rice;
}

domain::Value PluginManager::settingsFor(const domain::PluginManifest& manifest, const RicePlugins& rice,
                                         const domain::Value* item, std::string_view where)
{
    domain::Diagnostics diagnostics;
    const std::vector<const domain::Value*> layers{rice.settingsOf(manifest.id), item};
    domain::Value resolved = domain::resolvePluginConfig(manifest.config, layers, diagnostics, where);
    for (const auto& diagnostic : diagnostics.all())
    {
        log::warn("plugins: {}: {}", diagnostic.key, diagnostic.message);
    }
    resolveColors(manifest.config, resolved, rice);
    return resolved;
}

Result<bar::Plan> PluginManager::barPlan(const domain::Rice& rice)
{
    const std::scoped_lock lock(m_mutex);
    const auto entries = listLocked();
    const auto entryOf = [&](std::string_view id) -> const PluginEntry* {
        const auto found = std::ranges::find(entries, id, &PluginEntry::id);
        return found == entries.end() || !found->manifest ? nullptr : &*found;
    };
    domain::Rice skinned = rice;
    for (auto& config : skinned.bars)
    {
        if (config.skin.empty())
        {
            continue;
        }
        const PluginEntry* skin = entryOf(config.skin);
        if (skin == nullptr || !skin->manifest || !skin->manifest->skin)
        {
            log::warn("bar: skin '{}' is not installed; the bar uses its own settings", config.skin);
            continue;
        }
        config = domain::applySkin(config, *skin->manifest->skin);
    }
    const auto windows = domain::Color::parse(systemAccent());
    auto plan = bar::planFromRice(skinned, windows ? std::optional(*windows) : std::nullopt);
    if (!plan)
    {
        return plan;
    }
    const RicePlugins settings = RicePlugins::of(rice);
    for (auto& config : plan->bars)
    {
        for (auto* zone : {&config.left, &config.center, &config.right})
        {
            for (auto& item : *zone)
            {
                if (!item.isPlugin())
                {
                    continue;
                }
                const PluginEntry* entry = entryOf(item.id);
                if (entry == nullptr || !entry->manifest || !entry->manifest->widget)
                {
                    log::warn("bar: plugin widget '{}' is not installed", item.id);
                    continue;
                }
                item.config =
                    settingsFor(*entry->manifest, settings, &item.config, std::format("bar.{}", item.id));
                if (std::ranges::none_of(plan->plugins,
                                         [&](const bar::PlanPlugin& p) { return p.id == item.id; }))
                {
                    plan->plugins.push_back({entry->id, entry->folder, entry->dev, entry->stamp});
                }
            }
        }
    }
    return plan;
}

std::vector<domain::Tweak> PluginManager::tweaksFor(const domain::Rice& rice, std::vector<std::string>& notes)
{
    const std::scoped_lock lock(m_mutex);
    std::vector<domain::Tweak> tweaks;
    const auto entries = listLocked();
    for (const auto& requirement : rice.pluginRequirements)
    {
        const auto found = std::ranges::find(entries, requirement.id, &PluginEntry::id);
        if (found == entries.end() || !found->manifest)
        {
            continue; // not a tweak, or not installed: the bar and the host say so for their kinds
        }
        const PluginEntry& entry = *found;
        const domain::PluginManifest& manifest = *entry.manifest;
        if (!manifest.hasKind(domain::PluginKind::Tweak))
        {
            continue;
        }
        if (!requirement.version.matches(manifest.version))
        {
            notes.push_back(std::format("tweak plugin {} is version {}, the rice asks for {}: left out",
                                        entry.id, manifest.version.toString(),
                                        requirement.version.toString()));
            continue;
        }
        if (!entry.disabled.empty())
        {
            notes.push_back(std::format("tweak plugin {} is off ({})", entry.id, entry.disabled));
            continue;
        }
        bool restart = false;
        for (const auto& tweak : manifest.tweaks)
        {
            tweaks.push_back(tweak);
            restart = restart || tweak.needsExplorerRestart;
        }
        if (restart)
        {
            notes.push_back(
                std::format("{}: restart Explorer (or sign out and in) to see all of it", manifest.name));
        }
    }
    return tweaks;
}

plugins::HostPlan PluginManager::hostPlan(const std::optional<bar::Plan>& bars)
{
    const std::scoped_lock lock(m_mutex);
    const RicePlugins rice = ricePlugins();
    plugins::HostPlan plan;
    for (const auto& entry : listLocked())
    {
        const bool onBar = bars && std::ranges::any_of(bars->plugins, [&](const bar::PlanPlugin& p) {
                               return p.id == entry.id;
                           });
        // A plugin being written runs while it is: that is what `rmw plugin dev` is for.
        const bool wanted = entry.enabled || entry.dev || onBar ||
                            std::ranges::find(rice.required, entry.id) != rice.required.end();
        if (!wanted || !entry.manifest || !entry.manifest->hasScript())
        {
            continue;
        }
        if (!entry.disabled.empty())
        {
            log::info("plugins: {} stays off: {} (mira plugin enable {})", entry.id, entry.disabled, entry.id);
            continue;
        }
        if (entry.needsApproval())
        {
            log::warn("plugins: {} waits for approval of its permissions (mira plugin approve {})", entry.id,
                      entry.id);
            continue;
        }
        plugins::HostPlugin plugin;
        plugin.id = entry.id;
        plugin.folder = entry.folder;
        plugin.dev = entry.dev;
        plugin.granted =
            entry.manifest->permissions.intersect(entry.approved.value_or(domain::PluginPermissions{}));
        if (!entry.enabled && !entry.dev)
        {
            // What is copied is read only once the person turned that on: a look that has the plugin on its bar
            // does not.
            std::erase(plugin.granted.providers, "clipboard");
        }
        plugin.stamp = entry.stamp;
        plugin.language = m_language;
        plugin.config = settingsFor(*entry.manifest, rice, nullptr, std::format("plugins.{}", entry.id));
        plan.plugins.push_back(std::move(plugin));
    }
    return plan;
}

} // namespace rmw::core
