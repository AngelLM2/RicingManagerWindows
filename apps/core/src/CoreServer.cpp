#include "CoreServer.hpp"

#include "Import.hpp"
#include "JsonReports.hpp"
#include "Resident.hpp"
#include "WorkQueue.hpp"

#include "rmw/bar/Echo.hpp"
#include "rmw/bar/Plan.hpp"
#include "rmw/bar/Space.hpp"
#include "rmw/base/Limits.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/base/ScopeExit.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/base/Version.hpp"
#include "rmw/domain/CursorFiles.hpp"
#include "rmw/domain/IconArt.hpp"
#include "rmw/domain/Identifiers.hpp"
#include "rmw/domain/Images.hpp"
#include "rmw/domain/Parts.hpp"
#include "rmw/domain/RiceParser.hpp"
#include "rmw/domain/RiceWriter.hpp"
#include "rmw/modules/Export.hpp"
#include "rmw/modules/Wallpaper.hpp"
#include "rmw/platform/Apps.hpp"
#include "rmw/platform/Autostart.hpp"
#include "rmw/platform/Customizers.hpp"
#include "rmw/platform/FileSystem.hpp"
#include "rmw/platform/Keyboard.hpp"
#include "rmw/platform/NativeTaskbar.hpp"
#include "rmw/platform/Veil.hpp"
#include "rmw/plugins/HostPlan.hpp"
#include "rmw/tiling/Plan.hpp"
#include "rmw/tiling/Shared.hpp"
#include "rmw/video/Plan.hpp"

#include <windows.h>

#include <shellapi.h>

#include <objbase.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <format>
#include <future>
#include <iterator>
#include <utility>

namespace rmw::core
{
namespace
{

using ipc::Json;
using namespace std::chrono_literals;

constexpr auto kHelloTimeout = 5s;
constexpr auto kPoll = 1s;
constexpr std::chrono::milliseconds kAcceptBackOff{50};
constexpr std::chrono::milliseconds kAcceptMaxBackOff{2000};
constexpr auto kSendTimeout = 10s;
// Windows keeps broadcasting our own change for a moment after an operation (docs/03 §5.2).
constexpr auto kOwnChangesGrace = 4s;
constexpr auto kWindowAnswer = 10s;
constexpr std::chrono::milliseconds kLookSettles{
    700}; // the bars and the video of a look just applied show up
constexpr std::array<std::string_view, 35> kMethods = {
    "status.get",       "rice.validate",   "rice.apply",     "restore.original", "snapshot.list",
    "snapshot.restore", "monitors.list",   "action.run",     "action.list",      "module.inspect",
    "rice.export",      "settings.reload", "autostart.get",  "autostart.set",    "plugin.list",
    "plugin.approve",   "plugin.enable",   "plugin.disable", "plugin.dev",       "plugin.install",
    "plugin.remove",    "plugin.status",   "plugin.report",  "apps.list",        "rice.import",
    "recover",          "part.set",        "rice.applied",   "update.look",      "update.install",
    "lockscreen.drawn", "update.later",    "study.get",      "study.do",         "plugin.retry",
};
constexpr std::string_view kScheduleMeta = "appearance_schedule";
constexpr std::string_view kRotationMeta = "wallpaper_rotation";
// The slideshow plan of an apply that is running: it keeps its pages from the apply's clean-up
// and becomes the plan only once the apply worked (a crash in between leaves no plan behind).
constexpr std::string_view kRotationPendingMeta = "wallpaper_rotation_pending";
// The monitors that were there when a look gave them their pictures: another one gets its own when it comes.
constexpr std::string_view kDressedMonitorsMeta = "wallpaper_monitors";
// The rice.toml of the look as it was applied: what is in its file since is not on the screen yet.
constexpr std::string_view kRiceAppliedMeta = "rice_applied";
constexpr std::string_view kBarPlanMeta = "bar_plan";
constexpr std::string_view kWindowLookMeta = "window_look";     // the applied rice's [windows] (M14)
constexpr std::string_view kMachineIconsMeta = "machine_icons"; // rmw-elevated changed Shell Icons (M14)
// "Restore the original" began and the core's own part (bars, video, schedule...) has not ended yet.
constexpr std::string_view kRestorePendingMeta = "restore_pending";
constexpr std::string_view kBarOffMeta = "bar_off";
constexpr std::string_view kWallpaperMutedMeta = "wallpaper_muted";
constexpr std::string_view kBuddyRestsMeta = "buddy_rests";
constexpr std::string_view kPartsOffMeta = "parts_off"; // "bar,sounds": what the user left out of every look
// The last lock screen picture with widgets (its place in the store): tells it from any other that is on.
constexpr std::string_view kLockDrawnMeta = "lock_drawn";
constexpr std::wstring_view kLockDrawnFile = L"lockscreen.jpg"; // in <data>\bar, from rmw-bar
constexpr std::string_view kPlannedByMeta = "bar_plan_version"; // the app that wrote the bars' plan
// Other customizers that were running when the original Windows was taken at the first start: the first
// apply says so (it used to be taken there).
constexpr std::string_view kOriginalOthersMeta = "original_other_tools";
constexpr std::string_view kBarSourceMeta = "bar_source";
constexpr std::string_view kBarWorker = "bar";
constexpr std::string_view kVideoPlanMeta = "video_plan"; // also keeps the videos from the store's GC
constexpr std::string_view kVideoWorker = "wallpaper";
// Decoding 1080p takes ~55-110 MB (ADR-0006); 4K and two monitors more. A leak ends at this.
constexpr std::uint64_t kVideoMemoryLimit = std::uint64_t{768} << 20;
constexpr std::uint64_t kVideoMaxBytes = std::uint64_t{4} << 30;        // what one video may weigh
constexpr std::uint64_t kVideoStatusMaxBytes = std::uint64_t{64} << 10; // rmw-wallpaper's status.json
// A bar alone takes ~20 MB; with Mira's Start (its Slint compiled) ~55 MB, measured in the Sandbox.
constexpr std::uint64_t kBarMemoryLimit = std::uint64_t{320}
                                          << 20; // a net for leaks, not the budget: glass and photos
// rmw-bar's hidden window (apps/bar BarApp.cpp): asked to close, the bar leaves and gives back what it holds.
constexpr const wchar_t* kBarEventsClass = L"RicingManagerWindows.BarEvents";
// Its app bars removed and the strips handed back, the tray window gone: a fraction of a second.
constexpr auto kBarLeaveWait = 2s;
constexpr std::uint64_t kBarSpaceMaxBytes = std::uint64_t{64} << 10; // <data>\bar\space.json
constexpr std::string_view kTilerWorker = "tiler";
constexpr std::uint64_t kTilerMemoryLimit = std::uint64_t{64} << 20; // it keeps a list of windows
constexpr auto kTilerLeaveWait = 3s; // putting a few hundred windows back takes well under a second
constexpr auto kEndedAfter = 3s;     // a worker ended after its time is gone within 2 s (ChildProcess)
// The core stopping: clients finish (an operation running first), the workers leave. The window is
// answered all along; this only bounds it.
constexpr auto kStopAtMost = std::chrono::minutes(10);
constexpr std::string_view kPluginWorker = "plugins";
// 16 MB per plugin VM (docs/12 §6), a dozen plugins and the host itself.
constexpr std::uint64_t kPluginHostMemoryLimit = std::uint64_t{256} << 20;
// A plugin that brings the whole host down (hung in a C function, ate its memory) is stopped
// sooner than one whose callbacks just fail (3 times, in the host): twice in five minutes.
constexpr int kBlamesToDisable = 2;
constexpr auto kBlameWindow = std::chrono::minutes(5);
constexpr std::string_view kRiceCurrentMeta = "rice_current";   // the folder of the rice applied last
constexpr std::string_view kRicePreviousMeta = "rice_previous"; // the one before it (rice.undo)
// Outside state.db on purpose: a damaged database must not hide a crash loop.
constexpr std::wstring_view kStartupAttemptsFile = L"startup-attempts";

std::chrono::steady_clock::rep nowTicks() noexcept
{
    return std::chrono::steady_clock::now().time_since_epoch().count();
}

// Asks a worker to leave through its hidden window: every top-level window of `windowClass` that
// process `pid` owns (0: whichever process) gets WM_CLOSE.
void postClose(const wchar_t* windowClass, std::uint32_t pid) noexcept
{
    for (HWND window = FindWindowExW(nullptr, nullptr, windowClass, nullptr); window != nullptr;
         window = FindWindowExW(nullptr, window, windowClass, nullptr))
    {
        DWORD owner = 0;
        GetWindowThreadProcessId(window, &owner);
        if (pid == 0 || owner == pid)
        {
            PostMessageW(window, WM_CLOSE, 0, 0);
        }
    }
}

int readStartupAttempts(const std::filesystem::path& file)
{
    auto bytes = platform::readFileLimited(file, 32);
    if (!bytes)
    {
        return 0;
    }
    const auto* text = reinterpret_cast<const char*>(bytes->data());
    int value = 0;
    const auto [ptr, ec] = std::from_chars(text, text + bytes->size(), value);
    return ec == std::errc{} && value >= 0 && value < 1000 ? value : 0;
}

void writeStartupAttempts(const std::filesystem::path& file, int attempts)
{
    const std::string text = std::to_string(attempts);
    const auto* bytes = reinterpret_cast<const std::byte*>(text.data());
    if (auto written = platform::writeFileAtomic(file, std::span(bytes, text.size())); !written)
    {
        log::warn("cannot record the start: {}", written.error().toString());
    }
}

// A picture's name in the store, in small letters: Windows may write the rest of its path in another way.
std::string storedName(std::string_view path)
{
    const auto slash = path.find_last_of("\\/");
    std::string name(slash == std::string_view::npos ? path : path.substr(slash + 1));
    std::ranges::transform(name, name.begin(), [](char c) {
        return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    });
    return name;
}

// The name of the lock screen's picture in a state of its module; "" with Windows Spotlight on.
std::string lockFileOn(const Json& state)
{
    const Json picture = json::memberOr(state, "picture", Json::object());
    return json::boolOr(picture, "spotlight", false) ? std::string()
                                                     : storedName(json::stringOr(picture, "file", ""));
}

// Windows' accent color (DWM keeps it as ABGR), for particles in "palette.accent".
domain::Color systemAccent()
{
    DWORD value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, LR"(Software\Microsoft\Windows\DWM)", L"AccentColor",
                     RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
    {
        return {0x00, 0x78, 0xD4};
    }
    return {static_cast<std::uint8_t>(value & 0xFFU), static_cast<std::uint8_t>((value >> 8U) & 0xFFU),
            static_cast<std::uint8_t>((value >> 16U) & 0xFFU)};
}

std::string timeText(domain::TimeOfDay time)
{
    return std::format("{:02}:{:02}", time.hour, time.minute);
}

// meta "appearance_schedule" = "HH:MM-HH:MM" (light at, dark at).
std::string scheduleText(const domain::AppearanceSchedule& schedule)
{
    return timeText(schedule.lightAt) + "-" + timeText(schedule.darkAt);
}

std::optional<domain::AppearanceSchedule> parseScheduleText(std::string_view text)
{
    const auto dash = text.find('-');
    if (dash == std::string_view::npos)
    {
        return std::nullopt;
    }
    auto light = domain::TimeOfDay::parse(text.substr(0, dash));
    auto dark = domain::TimeOfDay::parse(text.substr(dash + 1));
    if (!light || !dark)
    {
        return std::nullopt;
    }
    return domain::AppearanceSchedule{*light, *dark};
}

bool sameSchedule(const std::optional<domain::AppearanceSchedule>& a,
                  const std::optional<domain::AppearanceSchedule>& b) noexcept
{
    if (a.has_value() != b.has_value())
    {
        return false;
    }
    return !a || (a->lightAt == b->lightAt && a->darkAt == b->darkAt);
}

std::string utf8Path(const std::filesystem::path& path)
{
    const auto text = path.u8string();
    return {text.begin(), text.end()};
}

struct LoadedRice
{
    std::filesystem::path folder;
    domain::Diagnostics diagnostics;
    Result<domain::Rice> rice = fail(ErrorCode::Unknown, "not loaded");
    std::string stamp; // of the very text it was read from (bar::Echoes)
};

// Reads <folder>\rice.toml (untrusted) with the manifest size limit.
Result<LoadedRice> loadRice(const Json& params)
{
    const std::string path = json::stringOr(params, "path", "");
    if (path.empty())
    {
        return fail(ErrorCode::InvalidArgument, "missing 'path' (the rice folder)");
    }
    auto wide = utf8To16(path);
    if (!wide)
    {
        return std::unexpected(std::move(wide.error()));
    }
    LoadedRice loaded;
    loaded.folder = std::filesystem::path(*wide);
    std::error_code ec;
    if (!std::filesystem::is_directory(loaded.folder, ec))
    {
        return fail(ErrorCode::NotFound, std::format("'{}' is not a folder", path));
    }
    auto bytes = platform::readFileLimited(loaded.folder / L"rice.toml", limits::kManifestMaxBytes);
    if (!bytes)
    {
        return std::unexpected(std::move(bytes.error()).withContext("read rice.toml"));
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    loaded.rice = domain::parseRice(text, loaded.diagnostics);
    loaded.stamp = bar::stampOf(text);
    return loaded;
}

// rmw-elevated's request for a rice's [icons.machine]: each .ico read from the rice's folder (the
// parser checked its path), checked, and named by its hash (rmw-elevated checks the bytes it reads
// against it).
Result<machine::Command> machineCommand(const domain::Rice& rice, const std::filesystem::path& folder,
                                        engine::ContentStore& store)
{
    machine::Command command{machine::Command::Kind::SetShellIcons, {}};
    if (!rice.icons)
    {
        return command;
    }
    engine::StoreAssetSink sink(store, folder);
    for (const auto& [icon, file] : rice.icons->machine)
    {
        auto bytes = sink.readPackageFile(file, limits::kIconMaxBytes);
        if (!bytes)
        {
            return std::unexpected(std::move(bytes.error()));
        }
        if (auto valid = domain::validateIconFile(*bytes); !valid)
        {
            return std::unexpected(std::move(valid.error()).withContext(file));
        }
        auto digest = platform::sha256(*bytes);
        auto relative = utf8To16(file);
        if (!digest || !relative)
        {
            return fail(ErrorCode::InvalidData, std::format("cannot read {}", file));
        }
        std::error_code ec;
        const auto source = std::filesystem::weakly_canonical(folder / *relative, ec);
        command.icons.push_back({icon, platform::toHex(*digest), source.native()});
    }
    // The pack's, for the ones the rice has no file for: drawn here, and read by rmw-elevated from our store.
    for (std::size_t i = 0; rice.icons->pack && i < domain::kMachineIconCount; ++i)
    {
        const auto icon = static_cast<domain::MachineIcon>(i);
        if (std::ranges::find(command.icons, icon, &machine::IconRequest::icon) != command.icons.end())
        {
            continue;
        }
        const auto bytes =
            domain::drawIconFile(*rice.icons->pack, domain::iconColorsOf(rice), domain::subjectOf(icon));
        auto digest = platform::sha256(bytes);
        auto stored = sink.fromBytes(bytes, "ico");
        if (!digest || !stored)
        {
            return std::unexpected(std::move(!digest ? digest.error() : stored.error()));
        }
        command.icons.push_back({icon, platform::toHex(*digest), stored->native()});
    }
    return command;
}

// The same for the look a core state speaks of (its history keeps it as it was applied): nothing when it had
// none, or its files are gone.
std::optional<machine::Command> machineIconsOf(const Json& core, engine::ContentStore& store)
{
    const std::string folder = json::stringOr(core, "riceCurrent", "");
    const std::string text = json::stringOr(core, "riceApplied", "");
    if (folder.empty() || text.empty() || !json::boolOr(core, "machineIcons", false))
    {
        return std::nullopt;
    }
    domain::Diagnostics ignored;
    const auto rice = domain::parseRice(text, ignored);
    if (!rice || !rice->icons || (rice->icons->machine.empty() && !rice->icons->pack))
    {
        return std::nullopt;
    }
    auto command = machineCommand(*rice, std::filesystem::path(utf8To16Lossy(folder)), store);
    return command ? std::optional(std::move(*command)) : std::nullopt;
}

// "bar,sounds" <-> the parts it names; one this version does not know is dropped.
std::vector<std::string> partsFrom(std::string_view text)
{
    std::vector<std::string> parts;
    for (std::size_t from = 0; from <= text.size();)
    {
        const std::size_t comma = std::min(text.find(',', from), text.size());
        const std::string_view part = text.substr(from, comma - from);
        if (domain::findLookPart(part) != nullptr && std::ranges::find(parts, part) == parts.end())
        {
            parts.emplace_back(part);
        }
        from = comma + 1;
    }
    return parts;
}

std::string partsText(std::span<const std::string> parts)
{
    std::string text;
    for (const auto& part : parts)
    {
        text += (text.empty() ? "" : ",") + part;
    }
    return text;
}

} // namespace

// Marks an engine operation: change events until a moment after it are our own.
struct CoreServer::OperationMark
{
    explicit OperationMark(CoreServer& core) noexcept
        : m_core(&core)
    {
        m_core->m_operationRunning = true;
    }
    ~OperationMark()
    {
        m_core->m_lastOperationEnd = nowTicks();
        m_core->m_lastActivity = nowTicks();
        m_core->m_operationRunning = false;
    }
    OperationMark(const OperationMark&) = delete;
    OperationMark& operator=(const OperationMark&) = delete;
    OperationMark(OperationMark&&) = delete;
    OperationMark& operator=(OperationMark&&) = delete;

private:
    CoreServer* m_core;
};

CoreServer::CoreServer(CoreOptions options)
    : m_options(std::move(options))
    , m_stopping(CreateEventW(nullptr, TRUE, FALSE, nullptr))
    , m_lastActivity(nowTicks())
{
}

CoreServer::~CoreServer()
{
    beginStopping();
    m_workers.clear(); // joins
    if (m_helper)
    {
        m_helper->stop();
    }
    if (m_blame != nullptr)
    {
        CloseHandle(m_blame);
    }
    if (m_stopping != nullptr)
    {
        CloseHandle(m_stopping);
    }
}

void CoreServer::beginStopping() noexcept
{
    m_stop = true;
    if (m_stopping != nullptr)
    {
        SetEvent(m_stopping);
    }
}

Result<void> CoreServer::initialize()
{
    std::error_code ec;
    std::filesystem::create_directories(m_options.dataDirectory, ec);
    if (ec)
    {
        return fail(ErrorCode::Io, std::format("cannot create the data folder: {}", ec.message()),
                    ec.value());
    }

    // docs/06 §6: count this start before anything that could crash; a healthy minute or a clean
    // exit sets it back to zero.
    const auto attemptsFile = m_options.dataDirectory / kStartupAttemptsFile;
    const int attempts = readStartupAttempts(attemptsFile);
    if (m_options.safeModeRequested)
    {
        m_safeMode = SafeModeReason::Requested;
    }
    else if (attempts >= kSafeModeAfterCrashes)
    {
        m_safeMode = SafeModeReason::Crashes;
    }
    writeStartupAttempts(attemptsFile, attempts + 1);
    if (m_safeMode != SafeModeReason::None)
    {
        log::warn("safe mode ({}): nothing runs automatically",
                  m_safeMode == SafeModeReason::Requested ? "requested" : "the last starts crashed");
    }

    // A damaged state.db must not keep the core from ever starting (safe mode needs it too): it is
    // moved aside and a new one begins, the original snapshot coming back from its copy below.
    auto state = engine::StateDb::openOrReplace(m_options.dataDirectory / L"state.db", {}, m_stateMovedTo);
    if (!state)
    {
        return std::unexpected(std::move(state.error()).withContext("open state.db"));
    }
    if (m_stateMovedTo)
    {
        log::error("state.db was damaged: it was moved to {} and a new one is used; the history is gone, the "
                   "original Windows comes back from its copy",
                   utf16To8Lossy(m_stateMovedTo->native()));
    }
    m_state = std::make_unique<engine::StateDb>(std::move(*state));
    m_store = std::make_unique<engine::ContentStore>(m_options.dataDirectory / L"store");
    m_plugins = std::make_unique<PluginManager>(m_options.dataDirectory, *m_state);
    if (const auto self = platform::currentExecutable())
    {
        m_plugins->updateBundled(self->parent_path() / L"plugins" / L"examples");
    }
    if (auto base = platform::corePipeName())
    {
        const std::string token = platform::randomHex(16).value_or(std::to_string(GetCurrentProcessId()));
        m_bridgePipe = *base + L"-bridge-" + utf8To16Lossy(token);
        m_controlPipe = *base + L"-plugins-" + utf8To16Lossy(token);
    }
    SECURITY_ATTRIBUTES inheritable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    m_blame = CreateFileMappingW(INVALID_HANDLE_VALUE, &inheritable, PAGE_READWRITE, 0,
                                 sizeof(plugins::BlameRecord), nullptr);

    auto logic = makeModuleLogic();
    if (!logic)
    {
        return std::unexpected(std::move(logic.error()));
    }
    m_logic = std::move(*logic);

    engine::IModuleRunner* runner = nullptr;
    if (m_options.inProcess)
    {
        m_systems = std::make_unique<ModuleSystems>();
        runner = &m_systems->runner;
    }
    else
    {
        auto self = platform::currentExecutable();
        if (!self)
        {
            return std::unexpected(std::move(self.error()));
        }
        m_helper = std::make_unique<HelperModuleRunner>(*self, m_options.dataDirectory);
        runner = m_helper.get();
    }
    m_engine = std::make_unique<engine::RiceEngine>(*m_state, *m_store, m_logic->catalog, *runner);
    // The copy of the original lives next to the data folder, not in it: the folder lost with a rice still
    // on (uninstalled without restoring, data removed) turned the rice, or Windows' defaults, into the
    // "original" (v1.8). The copy v1.7-v1.8 kept inside moves out.
    std::filesystem::path dataFolder = m_options.dataDirectory.lexically_normal();
    if (!dataFolder.has_filename())
    {
        dataFolder = dataFolder.parent_path(); // "...\data\"
    }
    const std::filesystem::path durable =
        dataFolder.parent_path() / (dataFolder.filename().native() + L".original.json");
    if (std::error_code missing; !std::filesystem::exists(durable, missing))
    {
        std::filesystem::copy_file(m_options.dataDirectory / L"original.json", durable, missing);
    }
    m_engine->setOriginalBackup(durable);
    m_engine->setCoreState([this] { return coreState(); });
    if (auto original = m_engine->originalSnapshot(); !original)
    {
        log::error("original snapshot: {}", original.error().toString());
    }
    else if (!*original)
    {
        // "My original Windows" is taken the first time the app opens, before anything can change it: taken
        // at the first apply, a tray toggle, a schedule or a hotkey that came first had already changed it.
        const auto others = platform::detectOtherCustomizers();
        if (auto taken = m_engine->ensureBaseSnapshot(); !taken)
        {
            log::error("cannot take the original Windows now ({}); the first apply takes it",
                       taken.error().toString());
        }
        else if (*taken)
        {
            log::info("the original Windows was taken at the first start");
            std::string names;
            for (const auto& other : others)
            {
                names += (names.empty() ? "" : ", ") + other;
            }
            if (!names.empty())
            {
                if (auto noted = m_state->setMeta(kOriginalOthersMeta, names); !noted)
                {
                    log::warn("cannot note the other customizers: {}", noted.error().toString());
                }
            }
        }
    }
    if (!m_options.testPauseAfterModule.empty())
    {
        log::warn("TEST HOOK: pausing {} ms after module {}", m_options.testPause.count(),
                  m_options.testPauseAfterModule);
        m_engine->setAfterModuleHook([this](std::string_view module) {
            if (module == m_options.testPauseAfterModule)
            {
                std::this_thread::sleep_for(m_options.testPause);
            }
        });
    }

    if (auto saved = m_state->meta(kScheduleMeta); saved && *saved)
    {
        m_schedule = parseScheduleText(**saved);
    }
    if (auto saved = m_state->meta(kBarPlanMeta); saved && *saved)
    {
        m_barPlan = **saved;
    }
    if (auto saved = m_state->meta(kWindowLookMeta); saved && *saved)
    {
        if (auto look = tiling::parseLook(**saved))
        {
            m_windowLook = std::move(*look);
        }
    }
    if (auto saved = m_state->meta(kVideoPlanMeta); saved && *saved)
    {
        m_videoPlan = **saved;
    }
    if (auto saved = m_state->meta(kWallpaperMutedMeta); saved && *saved)
    {
        m_computer.muted = true;
    }
    if (auto saved = m_state->meta(kBuddyRestsMeta); saved && *saved)
    {
        m_buddyRests = true;
    }
    if (auto saved = m_state->meta(kBarOffMeta); saved && *saved)
    {
        m_barOff = **saved == "1";
    }
    if (auto saved = m_state->meta(kPartsOffMeta); saved && *saved)
    {
        m_partsOff = partsFrom(**saved);
    }
    if (auto saved = m_state->meta(kBarSourceMeta); saved && *saved)
    {
        if (auto folder = utf8To16(**saved))
        {
            m_barSource = std::filesystem::path(*folder);
        }
    }
    if (auto saved = m_state->meta(kRotationMeta); saved && *saved)
    {
        auto plan = json::parse(**saved);
        if (plan && plan->is_object())
        {
            m_rotation = std::move(*plan);
        }
    }
    // The slideshow plan of an apply a crash interrupted: that apply is undone below.
    if (auto pending = m_state->meta(kRotationPendingMeta); pending && *pending)
    {
        log::warn("the slideshow plan of an interrupted apply is dropped");
        [[maybe_unused]] auto dropped = m_state->setMeta(kRotationPendingMeta, std::nullopt);
    }

    if (m_safeMode != SafeModeReason::None)
    {
        // The undo itself may be what crashes: leave it for an explicit restore (or `rmw recover`,
        // which can also forget it without undoing it).
        log::warn("safe mode: an interrupted operation, if any, is not undone automatically");
        return {};
    }
    // A crash in the middle of an operation is always undone first (docs/03 §5).
    auto recovered = m_engine->recover();
    if (!recovered && recovered.error().code() == ErrorCode::Timeout)
    {
        // Windows may still be busy with the change the crash interrupted (a theme switch takes
        // its time): one more try once it has settled.
        log::warn("undo timed out ({}); trying again", recovered.error().message());
        std::this_thread::sleep_for(std::chrono::seconds(3));
        recovered = m_engine->recover();
    }
    if (!recovered)
    {
        log::error("could not undo the interrupted operation: {}", recovered.error().toString());
    }
    else if (*recovered)
    {
        log::warn("an interrupted operation was undone");
        if (const auto core = m_engine->takeInterruptedCore())
        {
            bringBack(*core); // its bars and its video had gone on already
        }
    }
    if (auto pending = m_state->meta(kRestorePendingMeta); recovered && pending && *pending)
    {
        // Windows' part came back (or was just finished); ours ends too, or the bars and the schedule of the
        // rice would return over the original.
        log::warn("the interrupted restore of the original Windows is finished");
        bringBack(Json::object());
        [[maybe_unused]] auto done = m_state->setMeta(kRestorePendingMeta, std::nullopt);
    }
    return {};
}

bool CoreServer::wantsResidency() const
{
    if (m_safeMode != SafeModeReason::None || schedule() || !rotation().empty() || barPlan() || videoPlan() ||
        tilerPlan())
    {
        return true;
    }
    if (m_plugins && !m_plugins->hostPlan(std::nullopt).plugins.empty())
    {
        return true; // plugins switched on (actions, rules) run without a rice
    }
    return loadSettings(m_options.dataDirectory).settings.needsResidency();
}

void CoreServer::markHealthy() const noexcept
{
    std::error_code ec;
    std::filesystem::remove(m_options.dataDirectory / kStartupAttemptsFile, ec);
}

int CoreServer::run(platform::PipeServer& server)
{
    log::info("core serving {}", utf16To8Lossy(server.name()));
    auto window = platform::MessageWindow::create([this](const platform::SystemEvent& event) {
        // The PC asleep is no worker's silence: woken, one may take a while to beat again (docs/03 §2.4).
        if (!m_stop && m_supervisor &&
            (event.kind == platform::SystemEventKind::Suspending ||
             event.kind == platform::SystemEventKind::Resumed))
        {
            m_supervisor->setSuspended(event.kind == platform::SystemEventKind::Suspending);
        }
        if (Resident* resident = m_resident.load(); resident != nullptr)
        {
            resident->onEvent(event);
        }
    });
    if (!window)
    {
        log::error("core window: {}", window.error().toString());
        return 1;
    }
    m_window = window->get();
    if (auto supervisor = platform::Supervisor::create(
            [this](const platform::WorkerEvent& event) { onWorkerEvent(event); }))
    {
        m_supervisor = std::move(*supervisor);
    }
    else
    {
        log::warn("no worker supervisor: {}", supervisor.error().toString());
    }
    // A bar that ended badly with the last core (both crashed) may have left strips of the screen set aside.
    giveBackBarSpace();
    WorkQueue work;
    Resident resident(*this, *m_window, work);
    m_resident = &resident;
    resident.start();

    std::jthread accept([this, &server](const std::stop_token& stop) { acceptLoop(server, stop); });
    const int code = m_window->run();
    beginStopping(); // the pipe closes at once: a new client finds nobody (and starts the next core)
    log::info("core stopping");
    // The rest stops on a thread of its own while this one keeps answering the system — a sign-out asks
    // every window (WM_QUERYENDSESSION), a broadcast waits for each — and drops what is posted to it. The
    // tray icon and the hotkeys go now.
    resident.closing();
    m_window->beginClosing();
    m_resident = nullptr;
    HANDLE done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::jthread ending([this, &accept, &work, done] {
        try
        {
            stopEverything(accept, work);
        }
        catch (const std::exception& e)
        {
            log::error("stopping: {}", e.what());
        }
        catch (...)
        {
            log::error("stopping: unknown exception");
        }
        if (done != nullptr)
        {
            SetEvent(done);
        }
    });
    if (done != nullptr)
    {
        [[maybe_unused]] const bool ended = m_window->pumpUntil(done, kStopAtMost);
    }
    ending.join();
    if (done != nullptr)
    {
        CloseHandle(done);
    }
    m_window = nullptr;
    markHealthy();
    log::info("core stopped");
    return code;
}

void CoreServer::stopEverything(std::jthread& accept, WorkQueue& work)
{
    accept.join(); // the pipe closed, every client thread joined (an operation running is finished first)
    work.stop();
    if (m_supervisor)
    {
        // Asked, the tiler puts every window back (it hides those of the other workspaces) and the bar gives
        // back the strips it set aside, Windows' taskbar and the tray's icons. Ended with the other workers
        // they could not (a clean exit, the tray's Exit, the installer's `rmw shutdown --wait`).
        bool asked = false;
        if (tilerRunning())
        {
            log::info("tiler: asking it to put every window back");
            asked = m_supervisor->leave(
                        kTilerWorker, [](std::uint32_t) { postClose(tiling::kControlClass, 0); },
                        kTilerLeaveWait) ||
                    asked;
        }
        asked = m_supervisor->leave(
                    kBarWorker, [](std::uint32_t pid) { postClose(kBarEventsClass, pid); }, kBarLeaveWait) ||
                asked;
        if (asked && !m_supervisor->waitLeft(kTilerLeaveWait + kEndedAfter))
        {
            log::warn("a worker did not leave in time; ended");
        }
    }
    m_supervisor.reset();  // ends the rest (a worker that left badly told onWorkerEvent first)
    putBackTiledWindows(); // a tiler that did not leave in time left its list behind
    giveBackBarSpace();    // a bar that did not, its strips
    if (barPlan())
    {
        // Windows' taskbar back, and its tray gets the icons the bar's tray held.
        platform::showNativeTaskbars();
        platform::askAppsForTrayIcons();
    }
    if (m_helper)
    {
        m_helper->stop();
    }
}

void CoreServer::acceptLoop(platform::PipeServer& server, const std::stop_token& stop)
{
    auto backOff = kAcceptBackOff;
    while (!m_stop && !stop.stop_requested())
    {
        auto connection = server.accept(kPoll, m_stopping);
        // Finished client threads are joined as we go.
        std::erase_if(m_workers, [](const Worker& worker) { return worker.done->load(); });
        if (connection)
        {
            backOff = kAcceptBackOff;
            ++m_clients;
            m_lastActivity = nowTicks();
            auto done = std::make_shared<std::atomic<bool>>(false);
            try
            {
                m_workers.push_back({done, std::jthread([this, done, c = std::move(*connection)]() mutable {
                                         // Nothing a client sends may end the core (docs/08 §3 rule 5).
                                         try
                                         {
                                             handleClient(std::move(c));
                                         }
                                         catch (const std::exception& e)
                                         {
                                             log::error("client: {}", e.what());
                                         }
                                         catch (...)
                                         {
                                             log::error("client: unknown exception");
                                         }
                                         *done = true;
                                     })});
            }
            catch (const std::exception& e)
            {
                --m_clients; // no thread for it: the connection closed with the lambda
                log::error("client: {}", e.what());
            }
            continue;
        }
        if (connection.error().code() == ErrorCode::Timeout ||
            connection.error().code() == ErrorCode::Cancelled)
        {
            continue;
        }
        // The server recycles its instance; waiting a little keeps an error that comes back at once
        // (no handles left, a pipe in a bad state) from spinning a core.
        log::warn("accept failed: {}", connection.error().toString());
        std::this_thread::sleep_for(backOff);
        backOff = std::min<std::chrono::milliseconds>(backOff * 2, kAcceptMaxBackOff);
    }
    // Before waiting for the clients: kept until the core ended, the pipe let new clients connect and
    // wait 10 s for a hello that never came ("busy"), then a new core found this one still there.
    server.close();
    beginStopping();
    m_workers.clear(); // joins: client loops see m_stop within a poll
}

bool CoreServer::idleExpired() noexcept
{
    if (m_clients > 0 || m_operationRunning)
    {
        return false;
    }
    const auto idleFor = std::chrono::steady_clock::duration(nowTicks() - m_lastActivity.load());
    return idleFor > m_options.idleExit;
}

bool CoreServer::ownChangesSettling() const noexcept
{
    if (m_operationRunning)
    {
        return true;
    }
    const auto since = std::chrono::steady_clock::duration(nowTicks() - m_lastOperationEnd.load());
    return since < kOwnChangesGrace;
}

std::optional<domain::AppearanceSchedule> CoreServer::schedule() const
{
    const std::scoped_lock lock(m_scheduleMutex);
    return m_schedule;
}

void CoreServer::setSchedule(std::optional<domain::AppearanceSchedule> schedule)
{
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (sameSchedule(m_schedule, schedule))
        {
            return;
        }
        m_schedule = schedule;
    }
    const std::string text = schedule ? scheduleText(*schedule) : std::string();
    if (auto saved =
            m_state->setMeta(kScheduleMeta, schedule ? std::optional<std::string_view>(text) : std::nullopt);
        !saved)
    {
        log::warn("cannot save the appearance schedule: {}", saved.error().toString());
    }
    log::info("appearance schedule: {}", schedule ? text : "off");
    notifyResident();
}

Json CoreServer::rotation() const
{
    const std::scoped_lock lock(m_scheduleMutex);
    return m_rotation;
}

void CoreServer::setRotation(const Json& plan)
{
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (m_rotation == plan)
        {
            return;
        }
        m_rotation = plan;
    }
    // The pages live in the store: the plan in meta keeps them from garbage collection.
    if (auto saved = m_state->setMeta(
            kRotationMeta, plan.empty() ? std::nullopt : std::optional<std::string>(json::dump(plan)));
        !saved)
    {
        log::warn("cannot save the slideshow plan: {}", saved.error().toString());
    }
    log::info("slideshows turned by the core: {}", plan.size());
    notifyResident();
}

std::optional<std::string> CoreServer::barPlan() const
{
    const std::scoped_lock lock(m_scheduleMutex);
    return m_barPlan;
}

bool CoreServer::barOff() const
{
    const std::scoped_lock lock(m_scheduleMutex);
    return m_barOff || std::ranges::find(m_partsOff, "bar") != m_partsOff.end();
}

std::vector<std::string> CoreServer::partsOff() const
{
    const std::scoped_lock lock(m_scheduleMutex);
    return m_partsOff;
}

void CoreServer::keepPartsOff(std::vector<std::string> off)
{
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (m_partsOff == off)
        {
            return;
        }
        m_partsOff = off;
    }
    const std::string text = partsText(off);
    if (auto saved = m_state->setMeta(kPartsOffMeta,
                                      text.empty() ? std::nullopt : std::optional<std::string_view>(text));
        !saved)
    {
        log::warn("cannot save the parts that are off: {}", saved.error().toString());
    }
    log::info("parts off: {}", text.empty() ? "none" : text);
}

void CoreServer::setStartOptions(bool winKey, domain::StartButton button, std::string language)
{
    if (m_plugins)
    {
        m_plugins->setLanguage(language); // (the plugins' host is told at the next refresh)
    }
    std::optional<std::string> plan;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (m_startWinKey == winKey && m_startButton == button && m_startLanguage == language)
        {
            return;
        }
        m_startWinKey = winKey;
        m_startButton = button;
        m_startLanguage = std::move(language);
        plan = m_barPlan;
    }
    if (plan)
    {
        writeBarPlan(plan, false); // the bar hears of it; switched off, it stays off
    }
}

void CoreServer::setPanels(bool ours)
{
    std::optional<std::string> plan;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (std::exchange(m_ourPanels, ours) == ours)
        {
            return;
        }
        plan = m_barPlan;
    }
    if (plan)
    {
        writeBarPlan(plan, false);
    }
}

void CoreServer::setOwnFiles(bool ours)
{
    std::optional<std::string> plan;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (std::exchange(m_ownFiles, ours) == ours)
        {
            return;
        }
        plan = m_barPlan;
    }
    if (plan)
    {
        writeBarPlan(plan, false);
    }
}

void CoreServer::setBuddy(domain::BuddySettings buddy)
{
    std::optional<std::string> plan;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        // Chosen again, it is meant to be seen. (The first time is the core reading its settings as it
        // starts.)
        const bool first = !std::exchange(m_buddyRead, true);
        if (m_buddy == buddy)
        {
            return;
        }
        m_buddy = std::move(buddy);
        plan = m_barPlan;
        if (!first)
        {
            m_buddyRests = false;
        }
    }
    [[maybe_unused]] const auto kept =
        m_state->setMeta(kBuddyRestsMeta, m_buddyRests ? std::optional<std::string_view>("1") : std::nullopt);
    writeBarPlan(plan, false);
    notifyResident();
}

void CoreServer::setUpdateNotice(std::optional<bar::UpdateNotice> notice)
{
    std::optional<std::string> plan;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        // (The first time, the plan kept from the last session may say one that is over.)
        if (std::exchange(m_noticeKnown, true) && m_updateNotice == notice)
        {
            return;
        }
        m_updateNotice = notice;
        plan = m_barPlan;
    }
    writeBarPlan(plan, false);
    notifyResident();
}

void CoreServer::setStudy(std::optional<bar::StudyNow> study)
{
    std::optional<std::string> plan;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (m_study == study)
        {
            return;
        }
        m_study = std::move(study);
        plan = m_barPlan;
    }
    if (plan)
    {
        writeBarPlan(plan, false); // (it is told to whoever is there: it brings no bar by itself)
        notifyResident();
    }
}

void CoreServer::restBuddy(bool rests)
{
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (m_buddyRests == rests)
        {
            return;
        }
        m_buddyRests = rests;
    }
    [[maybe_unused]] const auto kept =
        m_state->setMeta(kBuddyRestsMeta, rests ? std::optional<std::string_view>("1") : std::nullopt);
}

void CoreServer::writeBarPlan(const std::optional<std::string>& given, bool newBars)
{
    // The user's Win key choice (settings.toml) goes with the rice's bars.
    std::optional<std::string> plan = given;
    std::optional<domain::BuddySettings> buddy;
    bool notice = false;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        notice = m_updateNotice.has_value();
        buddy = m_buddy.there() && !m_buddyRests ? std::optional(m_buddy) : std::nullopt;
    }
    if (!plan && (buddy || notice))
    {
        plan = bar::toJson(bar::Plan{}); // no look, and the companion all the same
    }
    else if (plan && !buddy && !notice)
    {
        // There for the companion alone, it goes with it.
        if (const auto what = bar::planFromJson(*plan); what && !bar::hasLook(*what))
        {
            plan.reset();
        }
    }
    if (plan)
    {
        if (auto parsed = json::parse(*plan, {.maxBytes = limits::kManifestMaxBytes});
            parsed && parsed->is_object())
        {
            const std::scoped_lock lock(m_scheduleMutex);
            (*parsed)["start"]["winKey"] = m_startWinKey;
            (*parsed)["start"]["language"] = m_startLanguage;
            (*parsed)["start"]["button"] = domain::toString(m_startButton);
            (*parsed)["panels"]["ours"] = m_ourPanels;
            (*parsed)["ownFiles"] = m_ownFiles;
            (*parsed)["buddy"] = buddy ? bar::buddyToJson(*buddy) : Json(nullptr);
            (*parsed)["update"] = m_updateNotice ? bar::noticeToJson(*m_updateNotice) : Json(nullptr);
            (*parsed)["study"] = m_study ? bar::studyToJson(*m_study) : Json(nullptr);
            // Switched off, the bars go and the widgets stay. New bars are meant to be seen.
            (*parsed)["barsOff"] = m_barOff && !newBars;
            // What the user left out of every look stays in the plan, and does not show.
            Json off = Json::array();
            for (const auto& part : m_partsOff)
            {
                if (std::ranges::find(bar::planParts(), part) != bar::planParts().end())
                {
                    off.push_back(part);
                }
            }
            (*parsed)["off"] = std::move(off);
            plan = json::dumpPretty(*parsed);
        }
    }
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (m_barPlan == plan)
        {
            return;
        }
        m_barPlan = plan;
        if (plan && newBars)
        {
            m_barOff = false; // a new bar is meant to be seen
        }
    }
    if (auto saved =
            m_state->setMeta(kBarPlanMeta, plan ? std::optional<std::string_view>(*plan) : std::nullopt);
        !saved)
    {
        log::warn("cannot save the bar plan: {}", saved.error().toString());
    }
    if (plan && newBars)
    {
        [[maybe_unused]] const auto cleared = m_state->setMeta(kBarOffMeta, std::nullopt);
    }
    // rmw-bar follows the file: rewritten, it rebuilds its bars; gone, it leaves.
    const auto file = m_options.dataDirectory / L"bar" / L"bars.json";
    std::error_code ec;
    if (plan)
    {
        std::filesystem::create_directories(file.parent_path(), ec);
        const auto* bytes = reinterpret_cast<const std::byte*>(plan->data());
        if (auto written = platform::writeFileAtomic(file, std::span(bytes, plan->size())); !written)
        {
            log::error("cannot write the bar plan: {}", written.error().toString());
        }
    }
    else
    {
        std::filesystem::remove(file, ec);
    }
    log::info("bar plan: {}", plan ? "set" : "none");
    notifyResident();
}

void CoreServer::setBarOff(bool off)
{
    bool same = false;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        same = m_barOff == off;
        m_barOff = off;
    }
    if (same)
    {
        // On already, but the worker gave up after failing too often: "on" starts it again (it said
        // "nothing to change" and the bar stayed away until a rice was applied again). (Asked outside the
        // lock: barStatus() takes it.)
        if (!off && barPlan() && !json::boolOr(barStatus(), "running", false))
        {
            m_barRetry = true;
            notifyResident();
        }
        return;
    }
    if (auto saved = m_state->setMeta(kBarOffMeta, off ? std::optional<std::string_view>("1") : std::nullopt);
        !saved)
    {
        log::warn("cannot save the bar switch: {}", saved.error().toString());
    }
    log::info("bar: {}", off ? "off" : "on");
    if (const auto plan = barPlan())
    {
        writeBarPlan(plan, false); // the bars' process hears of it, if it has anything else to show
    }
    notifyResident();
}

bool CoreServer::barWanted() const
{
    const auto saved = barPlan();
    if (!saved)
    {
        return false;
    }
    auto plan = bar::planFromJson(*saved);
    if (!plan)
    {
        return !barOff(); // rmw-bar says what is wrong with it
    }
    const std::scoped_lock lock(m_scheduleMutex);
    plan->barsOff = m_barOff;
    plan->off = m_partsOff;
    return !bar::isEmpty(*plan);
}

std::optional<std::filesystem::path> CoreServer::barSource() const
{
    const std::scoped_lock lock(m_scheduleMutex);
    return m_barSource;
}

void CoreServer::setBarSource(const std::optional<std::filesystem::path>& folder)
{
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (m_barSource == folder)
        {
            return;
        }
        m_barSource = folder;
    }
    const std::string text = folder ? utf8Path(*folder) : std::string();
    if (auto saved =
            m_state->setMeta(kBarSourceMeta, folder ? std::optional<std::string_view>(text) : std::nullopt);
        !saved)
    {
        log::warn("cannot save the bar source: {}", saved.error().toString());
    }
    notifyResident();
}

std::optional<std::filesystem::path> CoreServer::liveRice() const
{
    // The rice that is applied; or, kept from the one before it, the bars' own.
    if (auto current = m_state->meta(kRiceCurrentMeta); current && *current && !(*current)->empty())
    {
        if (auto folder = utf8To16(**current))
        {
            return std::filesystem::path(*folder);
        }
    }
    return barSource();
}

Result<void> CoreServer::reloadBars()
{
    if (!liveRice())
    {
        return {};
    }
    const std::scoped_lock lock(m_operation);
    const auto source = liveRice(); // again: the operation that was under way may have taken the rice off
    if (!source)
    {
        return {};
    }
    auto loaded = loadRice(Json{{"path", utf8Path(*source)}});
    if (!loaded)
    {
        return std::unexpected(std::move(loaded.error()));
    }
    if (!loaded->rice)
    {
        // Half-typed, maybe: the bars stay as they are until the file is valid again.
        return std::unexpected(
            std::move(loaded->rice.error()).withContext("rice.toml has errors; the bars stay"));
    }
    auto plan = m_plugins->barPlan(*loaded->rice);
    if (!plan)
    {
        return std::unexpected(std::move(plan.error()));
    }
    m_plugins->setRicePlugins(RicePlugins::of(*loaded->rice)); // its plugin settings may have changed too
    bar::addAppIcons(*plan, *loaded->rice, loaded->folder);
    plan->riceStamp = loaded->stamp;
    const bool hid = barHidesTaskbar();
    const bar::Plan next = bar::after(shownPlan(), std::move(*plan), *source);
    // Bars that were switched off stay off when they change; the first ones of a rice are meant to be seen.
    const bool first =
        !next.sources.bars.empty() && barSource() != source && next.sources.bars == utf8Path(*source);
    writeBarPlan(bar::isEmpty(next) && next.bars.empty() ? std::nullopt : std::optional(bar::toJson(next)),
                 first);
    setBarSource(sourceOf(next));
    taskbarFollows(hid, &*loaded->rice);
    return {};
}

bar::Plan CoreServer::shownPlan() const
{
    const auto saved = barPlan();
    if (!saved)
    {
        return {};
    }
    auto plan = bar::planFromJson(*saved);
    if (!plan)
    {
        log::warn("bar plan: {}", plan.error().toString());
        return {};
    }
    // Written by a version that did not say where the bars came from.
    if (const auto source = barSource(); plan->sources.bars.empty() && !plan->bars.empty() && source)
    {
        plan->sources.bars = utf8Path(*source);
    }
    return std::move(*plan);
}

std::optional<std::filesystem::path> CoreServer::sourceOf(const bar::Plan& plan)
{
    auto folder = utf8To16(plan.sources.bars);
    return folder && !folder->empty() ? std::optional(std::filesystem::path(std::move(*folder)))
                                      : std::nullopt;
}

std::filesystem::path CoreServer::lockGround(const domain::Rice& whole, const std::filesystem::path& folder)
{
    if (whole.lockscreen && !whole.lockscreen->image.empty())
    {
        engine::StoreAssetSink assets(*m_store, folder);
        if (auto stored = assets.fromPackage(whole.lockscreen->image)) // there already: the module checked it
        {
            return *stored;
        }
    }
    const auto off = partsOff();
    if (whole.wallpaper && std::ranges::find(off, "wallpaper") == off.end() &&
        (whole.wallpaper->layout == domain::WallpaperLayout::Span || !whole.wallpaper->monitors.empty()))
    {
        return {}; // the one on the screen (of a video, the still under it)
    }
    // The person's own, as it was before any look.
    const auto original = m_engine->originalSnapshot();
    if (!original || !*original)
    {
        return {};
    }
    const Json state = json::memberOr(json::memberOr((*original)->modules, "lockscreen", Json::object()),
                                      "state", Json::object());
    const Json picture = json::memberOr(state, "picture", Json::object());
    std::error_code ec;
    for (const std::string_view key : {"copy", "file"})
    {
        const auto wide = utf8To16(json::stringOr(picture, key, ""));
        if (!wide || wide->empty())
        {
            continue;
        }
        std::filesystem::path file(*wide);
        if (file.is_absolute() && std::filesystem::is_regular_file(file, ec))
        {
            return file;
        }
    }
    return {};
}

std::optional<bar::LockPlan> CoreServer::lockPlanAfter(const domain::Rice& whole, const domain::Rice& rice,
                                                       const std::filesystem::path& folder)
{
    const std::string from = utf8Path(folder);
    std::optional<bar::LockPlan> lock = shownPlan().lock;
    if (rice.lockscreen && rice.lockscreen->setsPicture())
    {
        lock = bar::lockFromRice(whole, systemAccent());
        if (lock)
        {
            lock->source = from;
            lock->picture = lockGround(whole, folder);
        }
    }
    else if (lock && lock->source == from)
    {
        lock.reset(); // it had them, and has them no more
    }
    if (lock)
    {
        // Drawn again with every look: the wallpaper under them may be another, and the module may have put
        // the plain picture on.
        lock->turn = std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count();
    }
    return lock;
}

Result<Json> CoreServer::lockScreenDrawn()
{
    bar::Plan plan = shownPlan();
    if (!plan.lock)
    {
        return Json{{"set", false}}; // switched off while it was being drawn
    }
    auto applied = m_state->applied("lockscreen");
    if (!applied)
    {
        return std::unexpected(std::move(applied.error()));
    }
    bool theirs = !applied->contains("picture");
    if (!theirs)
    {
        auto drifted = m_engine->driftedFields("lockscreen");
        if (!drifted)
        {
            return std::unexpected(std::move(drifted.error()));
        }
        if (std::ranges::find(*drifted, "picture") != drifted->end())
        {
            // Windows may name our picture only after we stopped waiting for it: that is no choice of theirs.
            auto now = runner().capture("lockscreen", {});
            if (!now)
            {
                return std::unexpected(std::move(now.error()));
            }
            const auto drawn = m_state->meta(kLockDrawnMeta);
            const std::string shown = lockFileOn(now->state);
            const bool ours = !shown.empty() && ((drawn && *drawn && shown == storedName(**drawn)) ||
                                                 (plan.lock->picture.parent_path() == m_store->directory() &&
                                                  shown == storedName(utf8Path(plan.lock->picture))));
            theirs = !ours;
            if (theirs)
            {
                if (auto detached = m_engine->detach("lockscreen", {"picture"}); !detached)
                {
                    return std::unexpected(std::move(detached.error()));
                }
            }
        }
    }
    if (theirs)
    {
        log::info("lock screen: another picture was chosen; ours are not drawn anymore");
        plan.lock.reset();
        writeBarPlan(
            plan.bars.empty() && bar::isEmpty(plan) ? std::nullopt : std::optional(bar::toJson(plan)), false);
        return Json{{"set", false}};
    }
    auto bytes =
        platform::readFileLimited(m_options.dataDirectory / L"bar" / kLockDrawnFile, limits::kImageMaxBytes);
    if (!bytes)
    {
        return std::unexpected(std::move(bytes.error()).withContext("the lock screen's picture"));
    }
    const auto size = domain::rasterImageSize(*bytes);
    if (!size || size->width == 0 || size->height == 0 || size->width > limits::kImageMaxSide ||
        size->height > limits::kImageMaxSide ||
        static_cast<std::uint64_t>(size->width) * size->height > limits::kImageMaxPixels)
    {
        return fail(ErrorCode::InvalidData, "the lock screen's picture is not one");
    }
    auto stored = m_store->importBytes(*bytes, "jpg");
    if (!stored)
    {
        return std::unexpected(std::move(stored.error()));
    }
    const std::string file = utf8Path(*stored);
    // Written down first: the one before it is let go of when this one is on.
    if (auto noted = m_state->setMeta(kLockDrawnMeta, file); !noted)
    {
        return std::unexpected(std::move(noted.error()));
    }
    auto report = m_engine->applyFields(
        "lockscreen", Json{{"picture", Json{{"spotlight", false}, {"file", file}}}}, "Lock screen widgets");
    if (!report)
    {
        return std::unexpected(std::move(report.error()));
    }
    log::info("lock screen: {}", report->modules.empty() ? "as it was drawn before" : "drawn again");
    return Json{{"set", true}};
}

void CoreServer::giveLockScreenBack()
{
    const auto drawn = m_state->meta(kLockDrawnMeta);
    if (!drawn || !*drawn)
    {
        return;
    }
    const auto done = [this] {
        if (auto cleared = m_state->setMeta(kLockDrawnMeta, std::nullopt); !cleared)
        {
            log::warn("lock screen: {}", cleared.error().toString());
        }
    };
    const auto applied = m_state->applied("lockscreen");
    if (!applied)
    {
        return;
    }
    const auto now = runner().capture("lockscreen", {});
    if (!now)
    {
        log::warn("lock screen: {}", now.error().toString()); // still noted: looked at again the next time
        return;
    }
    const bool held = applied->contains("picture");
    const std::string name = storedName(**drawn);
    if (lockFileOn(now->state) != name)
    {
        // Another picture is on. Chosen by the person over ours: theirs from now on.
        if (held && lockFileOn(*applied) == name)
        {
            if (auto detached = m_engine->detach("lockscreen", {"picture"}); !detached)
            {
                log::warn("lock screen: {}", detached.error().toString());
            }
        }
        done();
        return;
    }
    const auto original = m_engine->originalSnapshot();
    const Json state =
        original && *original
            ? json::memberOr(json::memberOr((*original)->modules, "lockscreen", Json::object()), "state",
                             Json::object())
            : Json::object();
    const Json picture = json::memberOr(state, "picture", Json());
    if (!picture.is_object())
    {
        log::warn("lock screen: how it was is not known; the picture stays");
        return;
    }
    const Json fields{{"picture", picture}};
    Result<void> back;
    if (held)
    {
        if (auto applying = m_engine->applyFields("lockscreen", fields, "Lock screen widgets off"); !applying)
        {
            back = std::unexpected(std::move(applying.error()));
        }
    }
    else
    {
        // Not through the engine: it would take our picture for the person's, and keep it as the
        // original.
        back = runner().apply("lockscreen", fields);
    }
    if (!back)
    {
        // Restoring the original Windows still brings it back.
        log::warn("lock screen: the picture from before did not come back: {}", back.error().toString());
        return;
    }
    log::info("lock screen: the picture from before is back");
    if (held)
    {
        if (auto detached = m_engine->detach("lockscreen", {"picture"}); !detached)
        {
            log::warn("lock screen: {}", detached.error().toString());
        }
    }
    done();
}

void CoreServer::holdLockScreen()
{
    if (!shownPlan().lock)
    {
        return;
    }
    if (const auto applied = m_state->applied("lockscreen"); !applied || applied->contains("picture"))
    {
        return;
    }
    if (auto held = m_engine->applyFields("lockscreen", Json{{"picture", Json{{"keep", true}}}},
                                          "Lock screen widgets");
        !held)
    {
        log::warn("lock screen: {}", held.error().toString());
    }
}

bool CoreServer::barHidesTaskbar() const
{
    return bar::hidesNativeTaskbar(shownPlan());
}

std::optional<bool> CoreServer::originalAutoHide()
{
    const auto base = m_state->baseSnapshot();
    if (!base || !*base)
    {
        return std::nullopt;
    }
    const Json state =
        json::memberOr(json::memberOr((*base)->modules, "taskbar", Json::object()), "state", Json::object());
    const Json value = json::memberOr(state, "autohide", Json());
    return value.is_boolean() ? std::optional(value.get<bool>()) : std::nullopt;
}

void CoreServer::taskbarFollows(bool hid, const domain::Rice* rice)
{
    const bool hides = barHidesTaskbar();
    if (hid && !hides)
    {
        giveTaskbarBack(rice);
    }
    else if (!hid && hides)
    {
        // Without auto-hide the hidden taskbar would keep its strip of the screen.
        if (auto applied = m_engine->applyFields("taskbar", Json{{"autohide", true}}, "Taskbar"); !applied)
        {
            log::warn("bar: {}", applied.error().toString());
        }
    }
}

void CoreServer::giveTaskbarBackAfterOff()
{
    const std::scoped_lock lock(m_operation);
    const OperationMark mark(*this);
    bar::Plan plan = shownPlan();
    const bool hides = bar::hidesNativeTaskbar(plan);
    plan.barsOff = false;
    plan.off.clear();
    if (!hides && bar::hidesNativeTaskbar(plan)) // it did, while it was on
    {
        giveTaskbarBack(nullptr);
    }
}

void CoreServer::giveTaskbarBack(const domain::Rice* rice)
{
    // What the rice says of it (nullptr: the one that is on), or as it was on the first day.
    std::optional<bool> wanted;
    if (rice != nullptr)
    {
        wanted = rice->taskbar ? rice->taskbar->autohide : std::nullopt;
    }
    else if (const auto live = liveRice())
    {
        if (const auto loaded = loadRice(Json{{"path", utf8Path(*live)}});
            loaded && loaded->rice && loaded->rice->taskbar)
        {
            wanted = loaded->rice->taskbar->autohide;
        }
    }
    if (!wanted)
    {
        wanted = originalAutoHide();
    }
    if (auto applied =
            m_engine->applyFields("taskbar", Json{{"autohide", wanted.value_or(false)}}, "Taskbar");
        !applied)
    {
        log::warn("bar: Windows' taskbar stays in auto-hide: {}", applied.error().toString());
    }
}

void CoreServer::planAgainAfterUpdate()
{
    // A plan another version of the app wrote lacks what is new in this one (and an official rice may have
    // come with it): made again from the rice's file. Once: a rice that does not load now keeps the plan it
    // has.
    const auto by = m_state->meta(kPlannedByMeta);
    if (!by || (*by && **by == kVersion))
    {
        return;
    }
    [[maybe_unused]] auto noted = m_state->setMeta(kPlannedByMeta, kVersion);
    if (barPlan())
    {
        log::info("bar: the plan is another version's; made again");
        if (auto reloaded = reloadBars(); !reloaded)
        {
            log::warn("bar: {}", reloaded.error().toString());
        }
    }
}

Result<void> CoreServer::startBar()
{
    if (!m_supervisor)
    {
        return fail(ErrorCode::Unsupported, "no worker supervisor");
    }
    auto self = platform::currentExecutable();
    if (!self)
    {
        return std::unexpected(std::move(self.error()));
    }
    platform::WorkerSpec spec;
    spec.name = std::string(kBarWorker);
    spec.executable = self->parent_path() / L"rmw-bar.exe";
    spec.arguments =
        L"--plan " + platform::quoteArgument((m_options.dataDirectory / L"bar" / L"bars.json").native());
    if (!m_bridgePipe.empty())
    {
        spec.arguments += L" --bridge " + platform::quoteArgument(m_bridgePipe);
    }
    spec.memoryLimitBytes = kBarMemoryLimit;
    spec.hangAfter = std::chrono::milliseconds(2000);
    spec.startGrace = std::chrono::milliseconds(10'000);
    spec.endsWithCore = false; // it shows Windows' taskbar again if the core dies
    // The apps its Start and dock open live on their own: in its job they shared its memory ceiling
    // (a browser started from "All apps" passed the limit and was killed with the bar).
    spec.childrenLeaveJob = true;
    log::info("starting the bar");
    return m_supervisor->start(std::move(spec));
}

void CoreServer::stopBar()
{
    if (m_supervisor)
    {
        // Ended outright, it never gave back what it held: an empty strip stayed reserved after bar off.
        m_supervisor->leave(
            kBarWorker, [](std::uint32_t pid) { postClose(kBarEventsClass, pid); }, kBarLeaveWait);
    }
}

void CoreServer::giveBackPointer() const
{
    // While the animal is the pointer, Windows' arrow is a dot (apps/bar/src/DotPointer.hpp).
    const auto note = m_options.dataDirectory / L"bar" / L"pointer.ours";
    std::error_code ec;
    if (std::filesystem::remove(note, ec))
    {
        SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0);
        log::warn("pointer: a bar that ended badly had put its own; Windows' are back");
    }
}

void CoreServer::giveBackBarSpace()
{
    giveBackPointer();
    const std::scoped_lock lock(m_barSpaceMutex);
    const auto file = m_options.dataDirectory / L"bar" / L"space.json";
    auto bytes = platform::readFileLimited(file, kBarSpaceMaxBytes);
    if (!bytes)
    {
        return; // none: every bar gave back what it held (or never held any)
    }
    const std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    auto entries = bar::parseSpace(text);
    std::error_code ec;
    if (!entries)
    {
        log::warn("bar space: {}", entries.error().toString());
        std::filesystem::remove(file, ec);
        return;
    }
    std::size_t given = 0;
    bool kept = false;
    for (const auto& entry : *entries)
    {
        // NOLINTNEXTLINE(performance-no-int-to-ptr): the handle the bar wrote down
        const auto window = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(entry.window));
        if (IsWindow(window) != FALSE)
        {
            // A bar's window alive: that bar holds it (or the handle is another window's now). Never touched.
            kept = true;
            continue;
        }
        APPBARDATA data{};
        data.cbSize = sizeof(data);
        data.hWnd = window;
        SHAppBarMessage(ABM_REMOVE, &data); // the shell forgets it by its handle
        const RECT monitorRect{entry.monitor.left, entry.monitor.top, entry.monitor.right,
                               entry.monitor.bottom};
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (!entry.reserved.empty() &&
            GetMonitorInfoW(MonitorFromRect(&monitorRect, MONITOR_DEFAULTTONULL), &info) != FALSE)
        {
            // As the bar does when it leaves: the strip back in the work area, announced, so Explorer works
            // the area out again its own way (Windows' taskbar and other app bars stay out of it).
            const bar::Rect work{info.rcWork.left, info.rcWork.top, info.rcWork.right, info.rcWork.bottom};
            const bar::Rect area = bar::workAreaWithout(entry, work);
            RECT announced{area.left, area.top, area.right, area.bottom};
            SystemParametersInfoW(SPI_SETWORKAREA, 0, &announced, SPIF_SENDCHANGE);
        }
        ++given;
    }
    if (given > 0)
    {
        log::warn("bar space: a bar that ended badly held {} app bar(s); given back", given);
    }
    if (!kept)
    {
        std::filesystem::remove(file, ec);
    }
}

std::optional<std::string> CoreServer::videoPlan() const
{
    const std::scoped_lock lock(m_scheduleMutex);
    return m_videoPlan;
}

void CoreServer::setVideoPlan(const std::optional<std::string>& plan)
{
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (m_videoPlan == plan)
        {
            return;
        }
        m_videoPlan = plan;
    }
    if (auto saved =
            m_state->setMeta(kVideoPlanMeta, plan ? std::optional<std::string_view>(*plan) : std::nullopt);
        !saved)
    {
        log::warn("cannot save the video plan: {}", saved.error().toString());
    }
    // rmw-wallpaper follows the file: rewritten, it plays the new plan; gone, it leaves.
    const auto file = m_options.dataDirectory / L"wallpaper" / L"video.json";
    std::error_code ec;
    if (plan)
    {
        std::filesystem::create_directories(file.parent_path(), ec);
        const auto* bytes = reinterpret_cast<const std::byte*>(plan->data());
        if (auto written = platform::writeFileAtomic(file, std::span(bytes, plan->size())); !written)
        {
            log::error("cannot write the video plan: {}", written.error().toString());
        }
    }
    else
    {
        std::filesystem::remove(file, ec);
    }
    log::info("video plan: {}", plan ? "set" : "none");
    notifyResident();
}

Result<std::optional<std::string>> CoreServer::videoPlanFor(const domain::Rice& rice,
                                                            const std::filesystem::path& folder)
{
    if (!rice.wallpaper || rice.wallpaper->layout != domain::WallpaperLayout::PerMonitor)
    {
        return std::optional<std::string>();
    }
    video::Plan plan;
    plan.policy = video::policyOf(rice.wallpaper->policy);
    plan.background = rice.wallpaper->background.value_or(domain::Color{});
    const domain::Color accent = systemAccent();
    for (const auto& rule : rice.wallpaper->monitors)
    {
        video::Entry entry;
        entry.monitor = rule.match;
        entry.fit = rule.fit;
        if (rule.live())
        {
            entry.effects = video::effectsOf(rule.effects);
            for (const auto& layer : rule.particles)
            {
                entry.particles.push_back(video::particlesOf(layer, rice, accent));
            }
            switch (rule.kind)
            {
            case domain::WallpaperKind::Video:
            case domain::WallpaperKind::Image: {
                // Into the store: the rice's folder may move or go; the plan in meta keeps the copy.
                const bool isVideo = rule.kind == domain::WallpaperKind::Video;
                auto stored = m_store->import(folder / std::filesystem::path(utf8To16Lossy(rule.source)),
                                              isVideo ? kVideoMaxBytes : limits::kImageMaxBytes);
                if (!stored)
                {
                    return std::unexpected(
                        std::move(stored.error())
                            .withContext(std::format("{} '{}'", isVideo ? "video" : "picture", rule.source)));
                }
                entry.source = isVideo ? video::Source::Video : video::Source::Image;
                entry.file = std::move(*stored);
                break;
            }
            case domain::WallpaperKind::Color:
                // The color effects change one color once: the worker only draws it.
                entry.source = video::Source::Color;
                entry.color = video::applyMatrix(video::colorMatrix(entry.effects),
                                                 rule.color.value_or(domain::Color{}));
                entry.effects.brightness = 0.0;
                entry.effects.contrast = 1.0;
                entry.effects.saturation = 1.0;
                entry.effects.hue = 0.0;
                break;
            case domain::WallpaperKind::Slideshow:
                break; // never live (the parser leaves its effects out)
            }
        }
        plan.entries.push_back(std::move(entry));
    }
    if (!plan.hasLive())
    {
        return std::optional<std::string>();
    }
    return std::optional<std::string>(video::toJson(plan));
}

void CoreServer::writeComputer() const
{
    std::string text;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        text = video::toJson(m_computer);
    }
    const auto file = m_options.dataDirectory / L"wallpaper" / video::kComputerFile;
    if (const auto now = platform::readFileLimited(file, kVideoStatusMaxBytes);
        now && std::string_view(reinterpret_cast<const char*>(now->data()), now->size()) == text)
    {
        return;
    }
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (auto written =
            platform::writeFileAtomic(file, std::as_bytes(std::span(text.data(), text.size())));
        !written)
    {
        log::warn("cannot write what the PC says of wallpapers: {}", written.error().toString());
    }
}

void CoreServer::setGraphics(const domain::GraphicsSettings& graphics)
{
    {
        const std::scoped_lock lock(m_scheduleMutex);
        m_computer.graphics = graphics;
    }
    writeComputer();
}

void CoreServer::setWallpaperMuted(bool muted)
{
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (std::exchange(m_computer.muted, muted) == muted)
        {
            return;
        }
    }
    if (auto saved = m_state->setMeta(kWallpaperMutedMeta,
                                      muted ? std::optional<std::string_view>("1") : std::nullopt);
        !saved)
    {
        log::warn("cannot save the wallpaper's mute: {}", saved.error().toString());
    }
    writeComputer();
    log::info("the wallpaper's sound: {}", muted ? "off on this PC" : "as the look says");
    notifyResident();
}

bool CoreServer::wallpaperMuted() const
{
    const std::scoped_lock lock(m_scheduleMutex);
    return m_computer.muted;
}

bool CoreServer::wallpaperSounds() const
{
    const auto text = videoPlan();
    const auto plan = text ? video::planFromJson(*text) : fail(ErrorCode::NotFound, "no plan");
    return plan && plan->sounds();
}

Result<void> CoreServer::startVideo()
{
    if (!m_supervisor)
    {
        return fail(ErrorCode::Unsupported, "no worker supervisor");
    }
    auto self = platform::currentExecutable();
    if (!self)
    {
        return std::unexpected(std::move(self.error()));
    }
    platform::WorkerSpec spec;
    spec.name = std::string(kVideoWorker);
    spec.executable = self->parent_path() / L"rmw-wallpaper.exe";
    spec.arguments = L"--plan " + platform::quoteArgument(
                                      (m_options.dataDirectory / L"wallpaper" / L"video.json").native());
    spec.memoryLimitBytes = kVideoMemoryLimit;
    // docs/04 M6: a hung window thread is found in < 2 s (1.5 s of silence, plus the checks). The
    // thread beats every 250 ms and between the monitors while it builds the decoders.
    spec.hangAfter = std::chrono::milliseconds(1500);
    spec.startGrace = std::chrono::milliseconds(10'000);
    spec.endsWithCore = true; // Windows' wallpaper (the fallback image) is underneath anyway
    log::info("starting the video wallpaper");
    return m_supervisor->start(std::move(spec));
}

void CoreServer::stopVideo()
{
    if (m_supervisor)
    {
        m_supervisor->stop(kVideoWorker);
    }
}

Json CoreServer::videoStatus() const
{
    Json status{{"configured", videoPlan().has_value()}, {"running", false}, {"muted", wallpaperMuted()}};
    if (!m_supervisor)
    {
        return status;
    }
    for (const auto& worker : m_supervisor->status())
    {
        if (worker.name != kVideoWorker)
        {
            continue;
        }
        status["running"] = worker.running;
        status["pid"] = worker.pid;
        status["restarts"] = worker.restarts;
        status["disabled"] = worker.disabled;
        status["lastFailure"] = static_cast<int>(worker.lastFailure);
        if (!worker.running)
        {
            continue;
        }
        // What rmw-wallpaper says it plays on each monitor (and why not).
        auto bytes = platform::readFileLimited(m_options.dataDirectory / L"wallpaper" / L"status.json",
                                               kVideoStatusMaxBytes);
        if (!bytes)
        {
            continue;
        }
        auto played =
            json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
        if (played && played->is_object())
        {
            for (const char* key : {"adapter", "error", "monitors", "sound", "instead"})
            {
                if (played->contains(key))
                {
                    status[key] = (*played)[key];
                }
            }
        }
    }
    return status;
}

void CoreServer::setTiling(const domain::TilingSettings& settings)
{
    {
        const std::scoped_lock lock(m_scheduleMutex);
        m_tiling = settings;
    }
    refreshTilerPlan();
}

void CoreServer::refreshTilerPlan()
{
    std::optional<std::string> plan;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        // Tiling, or the rice's window look alone: rmw-tiler does both.
        if (m_tiling.enabled || m_windowLook)
        {
            tiling::Plan tiler;
            tiler.settings = m_tiling;
            tiler.border = m_tiling.borderColor.value_or(systemAccent());
            tiler.settings.borderColor.reset();
            tiler.look = m_windowLook;
            plan = tiling::toJson(tiler);
        }
        if (plan == m_tilerPlan)
        {
            return;
        }
        m_tilerPlan = plan;
    }
    // rmw-tiler follows the file: rewritten, it takes the new plan; gone, it puts every window back
    // and leaves.
    const auto file = m_options.dataDirectory / L"tiler" / L"plan.json";
    std::error_code ec;
    if (plan)
    {
        std::filesystem::create_directories(file.parent_path(), ec);
        const auto* bytes = reinterpret_cast<const std::byte*>(plan->data());
        if (auto written = platform::writeFileAtomic(file, std::span(bytes, plan->size())); !written)
        {
            log::error("cannot write the tiler plan: {}", written.error().toString());
        }
    }
    else
    {
        std::filesystem::remove(file, ec);
    }
    log::info("tiler plan: {}", plan ? "set" : "none");
    notifyResident();
}

struct CoreServer::MachineJob
{
    bool restore = false;
    std::atomic<bool> done{false};
    std::atomic<DWORD> code{STILL_ACTIVE};
};

void CoreServer::setLookChange(domain::LookChange change)
{
    const std::scoped_lock lock(m_scheduleMutex);
    m_lookChange = change;
}

std::unique_ptr<platform::Veil> CoreServer::coverScreen(const domain::Rice* next)
{
    // Windows' taskbar stays away when our bars are in its place before and after.
    const bool away =
        next != nullptr && barHidesTaskbar() &&
        (next->bars.empty() || std::ranges::any_of(next->bars, [](const domain::BarConfig& bar) {
             return domain::withStyle(bar).hideNativeTaskbar;
         }));
    domain::LookChange change{};
    {
        const std::scoped_lock lock(m_scheduleMutex);
        change = m_lookChange;
    }
    using platform::VeilEffect;
    return platform::Veil::cover(change == domain::LookChange::Fade      ? VeilEffect::Fade
                                 : change == domain::LookChange::Curtain ? VeilEffect::Curtain
                                 : change == domain::LookChange::Wave    ? VeilEffect::Wave
                                                                         : VeilEffect::Grow,
                                 away ? platform::hiddenNativeTaskbars() : std::vector<void*>{});
}

void CoreServer::setMachineIcons(bool allowed)
{
    const std::scoped_lock lock(m_scheduleMutex);
    m_machineIconsAllowed = allowed;
}

void CoreServer::collectMachineJob()
{
    std::shared_ptr<MachineJob> job;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        job = m_machineJob;
    }
    if (!job || !job->done.load())
    {
        return;
    }
    // A restore that worked: nothing of ours is left on the machine. (A set that failed keeps the
    // mark: a restore later finds nothing to put back, which is harmless.)
    if (job->restore && job->code.load() == 0)
    {
        [[maybe_unused]] auto cleared = m_state->setMeta(kMachineIconsMeta, std::nullopt);
    }
    const std::scoped_lock lock(m_scheduleMutex);
    if (m_machineJob == job)
    {
        m_machineJob.reset();
    }
}

void CoreServer::runMachineHelper(const machine::Command& command)
{
    collectMachineJob();
    auto self = platform::currentExecutable();
    auto line = machine::commandLine(command);
    if (!self || !line)
    {
        log::error("machine icons: {}", !self ? self.error().toString() : line.error().toString());
        return;
    }
    auto job = std::make_shared<MachineJob>();
    job->restore = command.kind == machine::Command::Kind::RestoreDefaults;
    if (!job->restore)
    {
        // Marked now: whatever happens to this core, a later restore asks rmw-elevated to put back.
        [[maybe_unused]] auto marked = m_state->setMeta(kMachineIconsMeta, "1");
    }
    {
        const std::scoped_lock lock(m_scheduleMutex);
        m_machineJob = job;
    }
    std::thread([job, executable = self->parent_path() / L"rmw-elevated.exe", parameters = std::move(*line)] {
        try
        {
            if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
            {
                SHELLEXECUTEINFOW info{};
                info.cbSize = sizeof(info);
                info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
                info.lpVerb = L"runas";
                info.lpFile = executable.c_str();
                info.lpParameters = parameters.c_str();
                info.nShow = SW_HIDE;
                if (ShellExecuteExW(&info) != FALSE && info.hProcess != nullptr)
                {
                    WaitForSingleObject(info.hProcess, INFINITE);
                    DWORD code = 1;
                    GetExitCodeProcess(info.hProcess, &code);
                    CloseHandle(info.hProcess);
                    job->code = code;
                    log::info("machine icons: rmw-elevated {} ended ({})", job->restore ? "restore" : "set",
                              code);
                }
                else
                {
                    log::warn("machine icons: Windows did not start rmw-elevated ({}; declined?)",
                              GetLastError());
                }
                CoUninitialize();
            }
        }
        catch (...) // NOLINT(bugprone-empty-catch): the job just stays not done
        {
        }
        job->done = true;
    }).detach();
}

void CoreServer::setWindowLook(const std::optional<tiling::WindowLook>& look)
{
    {
        const std::scoped_lock lock(m_scheduleMutex);
        if (m_windowLook == look)
        {
            return;
        }
        m_windowLook = look;
    }
    const std::string text = look ? tiling::toJson(*look) : std::string();
    if (auto saved =
            m_state->setMeta(kWindowLookMeta, look ? std::optional<std::string_view>(text) : std::nullopt);
        !saved)
    {
        log::warn("cannot save the window look: {}", saved.error().toString());
    }
    log::info("window look: {}", look ? "the rice's" : "Windows' own");
    refreshTilerPlan();
}

std::optional<std::string> CoreServer::tilerPlan() const
{
    const std::scoped_lock lock(m_scheduleMutex);
    return m_tilerPlan;
}

Result<void> CoreServer::startTiler()
{
    if (!m_supervisor)
    {
        return fail(ErrorCode::Unsupported, "no worker supervisor");
    }
    auto self = platform::currentExecutable();
    if (!self)
    {
        return std::unexpected(std::move(self.error()));
    }
    platform::WorkerSpec spec;
    spec.name = std::string(kTilerWorker);
    spec.executable = self->parent_path() / L"rmw-tiler.exe";
    spec.arguments =
        L"--plan " + platform::quoteArgument((m_options.dataDirectory / L"tiler" / L"plan.json").native());
    spec.memoryLimitBytes = kTilerMemoryLimit;
    spec.hangAfter = std::chrono::milliseconds(2000);
    spec.startGrace = std::chrono::milliseconds(10'000);
    spec.endsWithCore = false; // it puts every window back when the core is gone
    log::info("starting the tiler");
    return m_supervisor->start(std::move(spec));
}

void CoreServer::stopTiler(bool force)
{
    if (!force)
    {
        if (HWND control = FindWindowW(tiling::kControlClass, nullptr))
        {
            PostMessageW(control, WM_CLOSE, 0, 0);
        }
        return;
    }
    const bool running = tilerRunning();
    if (m_supervisor)
    {
        m_supervisor->stop(kTilerWorker);
    }
    if (running)
    {
        afterTilerFailed();
    }
    else
    {
        putBackTiledWindows();
    }
}

bool CoreServer::tilerRunning() const
{
    return json::boolOr(tilerStatus(), "running", false);
}

void CoreServer::afterTilerFailed() const
{
    putBackTiledWindows();
    // Its key hook holds the release of Ctrl, Alt, Win and Shift back for a moment: ended in that moment,
    // the key stayed down for every app (a click became Ctrl+click) until pressed again.
    platform::releaseModifiers();
}

Json CoreServer::tilerStatus() const
{
    Json status{{"configured", tilerPlan().has_value()}, {"running", false}};
    {
        const std::scoped_lock lock(m_scheduleMutex);
        status["tiling"] = m_tiling.enabled;
        status["windowLook"] = m_windowLook.has_value(); // rmw-tiler paints it, with tiling or alone
    }
    if (!m_supervisor)
    {
        return status;
    }
    for (const auto& worker : m_supervisor->status())
    {
        if (worker.name != kTilerWorker)
        {
            continue;
        }
        status["running"] = worker.running;
        status["pid"] = worker.pid;
        status["restarts"] = worker.restarts;
        status["disabled"] = worker.disabled;
        status["lastFailure"] = static_cast<int>(worker.lastFailure);
    }
    return status;
}

void CoreServer::putBackTiledWindows() const
{
    const auto file = m_options.dataDirectory / L"tiler" / L"windows.json";
    std::error_code ec;
    if (!std::filesystem::exists(file, ec))
    {
        return;
    }
    auto self = platform::currentExecutable();
    if (!self)
    {
        return;
    }
    platform::ChildOptions options;
    options.ownJob = false; // a moment's work that must finish even if the core goes
    auto child =
        platform::ChildProcess::spawn(self->parent_path() / L"rmw-tiler.exe",
                                      L"--restore " + platform::quoteArgument(file.native()), options);
    if (!child)
    {
        log::error("cannot put the tiled windows back: {}", child.error().toString());
        return;
    }
    log::info("putting the tiled windows back");
    child->detach();
}

Json CoreServer::barStatus() const
{
    Json status{{"configured", barPlan().has_value()}, {"off", barOff()}, {"running", false}};
    if (!m_supervisor)
    {
        return status;
    }
    for (const auto& worker : m_supervisor->status())
    {
        if (worker.name != kBarWorker)
        {
            continue;
        }
        status["running"] = worker.running;
        status["pid"] = worker.pid;
        status["restarts"] = worker.restarts;
        status["disabled"] = worker.disabled;
        status["lastFailure"] = static_cast<int>(worker.lastFailure);
    }
    return status;
}

void CoreServer::onWorkerEvent(const platform::WorkerEvent& event)
{
    if (event.name == kPluginWorker)
    {
        onPluginHostFailure(event);
        return;
    }
    const bool badly =
        event.kind == platform::WorkerEventKind::Failed ||
        event.kind == platform::WorkerEventKind::Disabled ||
        (event.kind == platform::WorkerEventKind::Left && event.failure != platform::WorkerFailure::None);
    if (event.name == kTilerWorker)
    {
        // Crashed, hung, given up on or ended before it left: no window stays hidden until (or unless) it
        // is back, no key stays down.
        if (badly)
        {
            afterTilerFailed();
        }
        return;
    }
    if (event.name != kBarWorker || event.kind == platform::WorkerEventKind::Started)
    {
        return;
    }
    // The bar is gone — crashed, hung, leaked, left or asked to: the strips it could not give back go
    // back (nothing when it did), Windows' taskbar must not stay hidden, and its tray gets every app's
    // icons again (the bar's tray window may have held some, ADR-0012).
    giveBackBarSpace();
    platform::showNativeTaskbars();
    platform::askAppsForTrayIcons();
    Resident* resident = m_resident.load();
    if (event.kind == platform::WorkerEventKind::Disabled && m_window != nullptr && resident != nullptr)
    {
        m_window->post([resident] { resident->onBarDisabled(); });
    }
}

void CoreServer::pluginStopped(const std::string& id)
{
    std::string name = id;
    if (const auto entry = m_plugins->find(id); entry && entry->manifest)
    {
        name = entry->manifest->name;
    }
    if (Resident* resident = m_resident.load(); m_window != nullptr && resident != nullptr)
    {
        auto names = std::make_shared<const std::pair<std::string, std::string>>(std::move(name), id);
        m_window->post([resident, names] { resident->onPluginStopped(names->first, names->second); });
    }
}

void CoreServer::notifyResident()
{
    if (Resident* resident = m_resident.load(); m_window != nullptr && resident != nullptr)
    {
        m_window->post([resident] { resident->refresh(); });
    }
}

Result<Json> CoreServer::onWindow(const std::function<Json()>& task)
{
    if (m_stop)
    {
        return fail(ErrorCode::Busy, "Mira is stopping");
    }
    auto promise = std::make_shared<std::promise<Json>>();
    auto answer = promise->get_future();
    m_window->post([promise, task] {
        try
        {
            promise->set_value(task());
        }
        catch (...)
        {
            promise->set_value(Json::object());
        }
    });
    if (answer.wait_for(kWindowAnswer) != std::future_status::ready)
    {
        return fail(ErrorCode::Timeout, "the core did not answer in time");
    }
    try
    {
        return answer.get();
    }
    catch (const std::future_error&)
    {
        // Dropped unrun: the core began stopping meanwhile.
        return fail(ErrorCode::Busy, "Mira is stopping");
    }
}

void CoreServer::handleClient(platform::PipeConnection connection)
{
    // However this ends (an exception included), the client is gone: the idle exit counts on it.
    const ScopeExit gone([this]() noexcept {
        m_lastActivity = nowTicks();
        --m_clients;
    });

    // The first message must be a compatible hello.
    auto first = connection.receive(kHelloTimeout);
    auto hello = first ? ipc::parseRequest(*first) : Result<ipc::Request>(std::unexpected(first.error()));
    if (!hello || hello->method != "hello" || m_stop)
    {
        return; // (stopping: closed unanswered, the client tries again and finds the next core)
    }
    if (auto compatible = ipc::checkHello(hello->params); !compatible)
    {
        [[maybe_unused]] const auto refused =
            connection.send(ipc::errorText(hello->id, ipc::rpcError(ipc::RpcCode::Incompatible,
                                                                    compatible.error().message())),
                            kSendTimeout);
        return;
    }
    Json helloReply = ipc::helloParams(kVersion);
    helloReply["pid"] = GetCurrentProcessId();
    helloReply["dataDirectory"] = utf8Path(m_options.dataDirectory);
    if (!connection.send(ipc::resultText(hello->id, helloReply), kSendTimeout))
    {
        return;
    }

    while (!m_stop)
    {
        auto message = connection.receive(kPoll);
        if (!message)
        {
            if (message.error().code() == ErrorCode::Timeout)
            {
                continue;
            }
            break; // disconnected or broken framing
        }
        m_lastActivity = nowTicks();
        auto request = ipc::parseRequest(*message);
        if (!request)
        {
            [[maybe_unused]] const auto refused =
                connection.send(ipc::errorText(nullptr, ipc::rpcError(ipc::RpcCode::InvalidRequest,
                                                                      request.error().message())),
                                kSendTimeout);
            break;
        }
        std::string reply;
        if (request->method == "shutdown")
        {
            platform::closeSettingsWindow(); // or an open window starts the core again
            beginStopping();
            m_window->quit(0);
            reply = ipc::resultText(request->id, Json::object());
        }
        else if (std::ranges::find(kMethods, request->method) == kMethods.end())
        {
            reply = ipc::errorText(request->id, ipc::rpcError(ipc::RpcCode::MethodNotFound, request->method));
        }
        else
        {
            reply = answer(*request);
        }
        if (!request->id.is_null() && !connection.send(reply, kSendTimeout))
        {
            break;
        }
    }
}

std::string CoreServer::answer(const ipc::Request& request)
{
    // A request that throws (a path that does not convert, a bad_alloc) is answered with an error;
    // the core and this client's other requests go on.
    try
    {
        auto result = dispatch(request);
        if (result)
        {
            return ipc::resultText(request.id, *result);
        }
        if (result.error().code() == ErrorCode::Busy)
        {
            return ipc::errorText(request.id, ipc::rpcError(ipc::RpcCode::Busy, result.error().message()));
        }
        log::warn("{} failed: {}", request.method, result.error().toString());
        return ipc::errorText(request.id, ipc::toRpcError(result.error()));
    }
    catch (const std::exception& e)
    {
        log::error("{} failed: {}", request.method, e.what());
        return ipc::errorText(request.id, ipc::rpcError(ipc::RpcCode::InternalError, e.what()));
    }
    catch (...)
    {
        log::error("{} failed: unknown exception", request.method);
        return ipc::errorText(request.id, ipc::rpcError(ipc::RpcCode::InternalError, "unexpected failure"));
    }
}

Result<Json> CoreServer::exclusive(const std::function<Result<Json>()>& operation, bool changesWindows)
{
    const std::unique_lock lock(m_operation, std::try_to_lock);
    if (!lock.owns_lock())
    {
        return fail(ErrorCode::Busy, "another operation is running; try again when it finishes");
    }
    std::optional<OperationMark> mark;
    if (changesWindows)
    {
        mark.emplace(*this);
    }
    if (m_options.testOperationDelay.count() > 0)
    {
        std::this_thread::sleep_for(m_options.testOperationDelay);
    }
    return operation();
}

Result<Json> CoreServer::perform(const domain::ActionCall& action, Origin origin)
{
    if (auto plugin = domain::parsePluginActionName(action.name))
    {
        // Not under the operation lock: the plugin may call actions of ours in turn.
        return runPluginAction(*plugin, Json::object(), origin);
    }
    Json params = Json::object();
    if (!action.ricePath.empty())
    {
        params["path"] = action.ricePath;
    }
    if (!action.app.empty())
    {
        params["app"] = action.app;
    }
    if (action.name == "launch.app")
    {
        return runAction(action.name, params, origin); // changes nothing of ours: no lock
    }
    const std::scoped_lock lock(m_operation); // automatic work waits its turn
    const OperationMark mark(*this);
    return runAction(action.name, params, origin);
}

Result<std::vector<std::string>> CoreServer::detachDrifted(const std::string& module)
{
    const std::scoped_lock lock(m_operation);
    if (ownChangesSettling())
    {
        return std::vector<std::string>{}; // what changed was probably us
    }
    auto drifted = m_engine->driftedFields(module);
    if (!drifted || drifted->empty())
    {
        return drifted;
    }
    if (auto detached = m_engine->detach(module, *drifted); !detached)
    {
        return std::unexpected(std::move(detached.error()));
    }
    std::string names;
    for (const auto& field : *drifted)
    {
        names += (names.empty() ? "" : ", ") + field;
    }
    log::info("{}: changed outside ({}); no longer managed", module, names);
    return drifted;
}

Result<void> CoreServer::reapply(const std::vector<std::string>& modules,
                                 const std::vector<std::string>& windowsResets)
{
    const std::scoped_lock lock(m_operation);
    const OperationMark mark(*this);
    auto report = m_engine->reapplyManaged(modules, windowsResets);
    if (!report)
    {
        return std::unexpected(std::move(report.error()));
    }
    for (const auto& module : report->modules)
    {
        log::info("reapplied {}", module);
    }
    return {};
}

Result<bool> CoreServer::syncSchedule()
{
    if (!schedule())
    {
        return false;
    }
    const std::scoped_lock lock(m_operation);
    const auto current = schedule(); // again: the operation that was under way may have ended it (a restore)
    if (!current)
    {
        return false;
    }
    const OperationMark mark(*this);
    domain::Rice rice;
    rice.meta.name = "Scheduled appearance";
    rice.appearance = domain::AppearanceConfig{};
    rice.appearance->mode = domain::ThemeMode::Schedule;
    rice.appearance->schedule = *current;
    auto report = m_engine->applyAutomatic(rice, {}, rice.meta.name);
    if (!report)
    {
        return std::unexpected(std::move(report.error()));
    }
    if (!report->modules.empty())
    {
        log::info("scheduled appearance applied");
    }
    return !report->modules.empty();
}

Result<void> CoreServer::turnPage(const std::string& field)
{
    const std::scoped_lock lock(m_operation);
    const OperationMark mark(*this);
    return turnPageLocked(field);
}

Result<void> CoreServer::turnPageLocked(const std::string& field)
{
    Json plan = rotation();
    const auto entry = plan.find(field);
    if (entry == plan.end())
    {
        return {};
    }
    auto applied = m_state->applied("wallpaper");
    if (!applied)
    {
        return std::unexpected(std::move(applied.error()));
    }
    const auto shown = applied->find(field);
    if (shown == applied->end())
    {
        // The user chose another wallpaper there (drift): this slideshow stops for good.
        log::info("{}: changed outside; its slideshow stops", field);
        plan.erase(field);
        setRotation(plan);
        return {};
    }
    const Json items = json::memberOr(*entry, "items", Json::array());
    if (!items.is_array() || items.size() < 2 ||
        !std::ranges::all_of(items, [](const Json& item) { return item.is_string(); }))
    {
        return fail(ErrorCode::InvalidData, std::format("{}: the slideshow plan is damaged", field));
    }
    const std::string current = json::stringOr(*shown, "file", "");
    const auto at = std::ranges::find(items, Json(current));
    const auto index = static_cast<std::size_t>(at - items.begin()); // == size when not found
    const std::size_t next =
        modules::nextPage(items.size(), index, json::boolOr(*entry, "shuffle", false), m_random());
    auto report = m_engine->applyFields("wallpaper", Json{{field, Json{{"file", items[next]}}}}, "Slideshow");
    if (!report)
    {
        return std::unexpected(std::move(report.error()));
    }
    return {};
}

Result<std::vector<std::string>> CoreServer::monitorKeys()
{
    const std::scoped_lock lock(m_operation);
    auto list = m_logic->topology.monitors();
    if (!list)
    {
        return std::unexpected(std::move(list.error()));
    }
    std::vector<std::string> keys;
    for (const auto& monitor : *list)
    {
        keys.push_back(monitor.identityKey);
    }
    return keys;
}

void CoreServer::rememberApplied(const domain::Rice& rice, std::string_view only)
{
    domain::Rice applied = rice;
    if (!only.empty())
    {
        if (const auto before = m_state->meta(kRiceAppliedMeta); before && *before)
        {
            domain::Diagnostics ignored;
            if (auto known = domain::parseRice(**before, ignored))
            {
                applied = std::move(*known);
                domain::takePart(applied, rice, only);
            }
        }
    }
    if (auto saved = m_state->setMeta(kRiceAppliedMeta, domain::writeRice(applied)); !saved)
    {
        log::warn("cannot save the look as it was applied: {}", saved.error().toString());
    }
}

void CoreServer::rememberMonitors()
{
    const auto monitors = m_logic->topology.monitors();
    if (!monitors)
    {
        return;
    }
    Json keys = Json::array();
    for (const auto& monitor : *monitors)
    {
        keys.push_back(monitor.identityKey);
    }
    if (auto saved = m_state->setMeta(kDressedMonitorsMeta, json::dump(keys)); !saved)
    {
        log::warn("cannot save the monitors: {}", saved.error().toString());
    }
}

Result<void> CoreServer::dressAgain(const std::vector<std::string>& keys)
{
    const std::scoped_lock lock(m_operation);
    // With the look gone, only what a restore could not bring back while the monitor was away: its picture
    // from before. (What the person had changed under the look is still written down as ours after a restore
    // that kept their changes, for a later one that brings everything back: that stays as they have it.)
    const bool live = liveRice().has_value();
    auto ours = live ? m_state->applied("wallpaper") : m_engine->stillToComeBack("wallpaper");
    if (!ours)
    {
        return std::unexpected(std::move(ours.error()));
    }
    Json fields = Json::object();
    for (const std::string& key : keys)
    {
        const std::string field = std::string(modules::kMonitorFieldPrefix) + key;
        if (const auto picture = ours->find(field); picture != ours->end())
        {
            fields[field] = *picture;
        }
    }
    if (fields.empty())
    {
        return {}; // no look had been on it
    }
    const OperationMark mark(*this);
    auto report = m_engine->applyFields("wallpaper", fields, "A monitor came back");
    if (!report)
    {
        return std::unexpected(std::move(report.error()));
    }
    log::info("{} monitor(s) that came back have {} again", fields.size(),
              live ? "the look's picture" : "their own picture");
    if (!live)
    {
        std::vector<std::string> back;
        for (const auto& [field, picture] : fields.items())
        {
            back.push_back(field);
        }
        return m_engine->detach("wallpaper", back); // restored now: not ours anymore
    }
    return {};
}

void CoreServer::dressMonitors(const std::vector<std::string>& keys)
{
    const std::scoped_lock lock(m_operation);
    const auto live = liveRice();
    const auto off = partsOff();
    const auto saved = m_state->meta(kDressedMonitorsMeta);
    const auto managed = m_state->appliedModules();
    if (!live || !saved || !*saved || !managed || std::ranges::find(off, "wallpaper") != off.end() ||
        std::ranges::find(*managed, "wallpaper") == managed->end())
    {
        return; // no look, or its pictures are not on: nothing to give
    }
    auto known = json::parse(**saved);
    if (!known || !known->is_array())
    {
        return;
    }
    std::vector<std::string> fresh;
    std::ranges::copy_if(keys, std::back_inserter(fresh), [&](const std::string& key) {
        return std::find(known->begin(), known->end(), Json(key)) == known->end();
    });
    if (fresh.empty())
    {
        return;
    }
    const OperationMark mark(*this);
    auto loaded = loadRice(Json{{"path", utf8Path(*live)}});
    const auto monitors = m_logic->topology.monitors();
    if (!loaded || !loaded->rice || !loaded->rice->wallpaper || !monitors)
    {
        return;
    }
    const domain::Rice& rice = *loaded->rice;
    engine::StoreAssetSink assets(*m_store, loaded->folder);
    // A slideshow the core turns: its pages for the new one too, before what is not in use is cleaned up.
    if (const auto pages = modules::wallpaperRotation(*rice.wallpaper, *monitors, assets))
    {
        Json turning = rotation();
        for (const std::string& key : fresh)
        {
            const std::string field = std::string(modules::kMonitorFieldPrefix) + key;
            if (const auto page = pages->find(field); page != pages->end())
            {
                turning[field] = *page;
            }
        }
        if (turning != rotation())
        {
            setRotation(turning);
        }
    }
    const auto desired = m_logic->wallpaper.desiredFromRice(rice, assets);
    if (!desired)
    {
        log::warn("a new monitor: {}", desired.error().toString());
        return;
    }
    Json fields = Json::object();
    for (const std::string& key : fresh)
    {
        const std::string field = std::string(modules::kMonitorFieldPrefix) + key;
        if (const auto wanted = desired->find(field); wanted != desired->end())
        {
            fields[field] = *wanted;
        }
        known->push_back(key);
    }
    if (!fields.empty())
    {
        log::info("{} new monitor(s) get the look's picture", fields.size());
        if (auto applied = m_engine->applyFields("wallpaper", fields, "New monitor"); !applied)
        {
            log::warn("a new monitor: {}", applied.error().toString());
            return;
        }
    }
    if (auto kept = m_state->setMeta(kDressedMonitorsMeta, json::dump(*known)); !kept)
    {
        log::warn("cannot save the monitors: {}", kept.error().toString());
    }
}

Result<Json> CoreServer::dispatch(const ipc::Request& request)
{
    const std::string& method = request.method;
    if (method == "status.get")
    {
        return status();
    }
    if (method == "rice.validate")
    {
        return validateRice(request.params);
    }
    if (method == "rice.apply")
    {
        // One part of the look alone, while it is being chosen ("quiet": not an entry of the history for each
        // color tried). One that is switched off goes on with its switch, not with this.
        const std::string only = json::stringOr(request.params, "only", "");
        if (!only.empty() && domain::findLookPart(only) == nullptr)
        {
            return fail(ErrorCode::InvalidArgument, std::format("a look has no part '{}'", only));
        }
        if (const auto off = partsOff(); std::ranges::find(off, only) != off.end())
        {
            return Json{{"partsOff", Json::array({only})}};
        }
        const bool quiet = !only.empty() && json::boolOr(request.params, "quiet", false);
        return exclusive([&] { return applyRice(request.params, quiet ? Origin::Automatic : Origin::User); });
    }
    if (method == "restore.original")
    {
        return exclusive([&] { return restore(request.params, true); });
    }
    if (method == "rice.applied")
    {
        auto folder = m_state->meta(kRiceCurrentMeta);
        auto text = m_state->meta(kRiceAppliedMeta);
        if (!folder || !text || !*folder || !*text)
        {
            return Json::object(); // none, or by a version that did not keep it
        }
        return Json{{"path", **folder}, {"toml", **text}};
    }
    if (method == "part.set")
    {
        return exclusive([&] { return setPart(request.params); });
    }
    if (method == "lockscreen.drawn")
    {
        return exclusive([&] { return lockScreenDrawn(); });
    }
    if (method == "snapshot.restore")
    {
        return exclusive([&] { return restore(request.params, false); });
    }
    if (method == "recover")
    {
        return exclusive([&] { return recoverInterrupted(request.params); });
    }
    if (method == "snapshot.list")
    {
        auto history = m_state->history();
        if (!history)
        {
            return std::unexpected(std::move(history.error()));
        }
        Json entries = Json::array();
        for (const auto& entry : *history)
        {
            entries.push_back({{"id", entry.id}, {"label", entry.label}, {"appliedAt", entry.appliedAt}});
        }
        return entries;
    }
    if (method == "monitors.list")
    {
        return monitors();
    }
    if (method == "action.list")
    {
        return Json(kActions);
    }
    if (method == "apps.list")
    {
        auto apps = platform::installedApps();
        if (!apps)
        {
            return std::unexpected(std::move(apps.error()));
        }
        Json list = Json::array();
        for (const auto& app : *apps)
        {
            list.push_back({{"id", app.id}, {"name", app.name}});
        }
        return list;
    }
    if (method == "module.inspect")
    {
        return exclusive([&] { return inspect(request.params); }, false);
    }
    if (method == "rice.export")
    {
        return exclusive([&] { return exportRice(request.params); }, false);
    }
    if (method == "rice.import")
    {
        return importRice(request.params);
    }
    if (method == "settings.reload")
    {
        Resident* resident = m_resident.load();
        if (resident == nullptr)
        {
            return fail(ErrorCode::Busy, "Mira is stopping");
        }
        return onWindow([resident] { return resident->reloadSettings(); });
    }
    if (method == "study.get" || method == "study.do")
    {
        Resident* resident = m_resident.load();
        if (resident == nullptr)
        {
            return fail(ErrorCode::Busy, "Mira is stopping");
        }
        const bool get = method == "study.get";
        auto answer = onWindow([resident, get, &request] { return resident->study(get ? Json() : request.params); });
        if (answer && answer->contains("problem"))
        {
            return fail(ErrorCode::InvalidArgument, json::stringOr(*answer, "problem", ""));
        }
        return answer;
    }
    if (method == "update.look" || method == "update.install" || method == "update.later")
    {
        Resident* resident = m_resident.load();
        if (resident == nullptr)
        {
            return fail(ErrorCode::Busy, "Mira is stopping");
        }
        if (method == "update.later")
        {
            return onWindow([resident] { return resident->updateLater(); });
        }
        const bool install = method == "update.install";
        auto answer = onWindow([resident, install] { return resident->update(install); });
        if (!answer)
        {
            return answer;
        }
        if (const std::string problem = json::stringOr(*answer, "problem", ""); !problem.empty())
        {
            return fail(json::boolOr(*answer, "busy", false) ? ErrorCode::Busy : ErrorCode::Unsupported,
                        problem);
        }
        return answer;
    }
    if (method == "autostart.get" || method == "autostart.set")
    {
        return autostart(request.params, method == "autostart.set");
    }
    if (method.starts_with("plugin."))
    {
        return pluginMethod(request);
    }
    // action.run
    const std::string name = json::stringOr(request.params, "name", "");
    const Json actionParams = json::memberOr(request.params, "params", Json::object());
    if (auto plugin = domain::parsePluginActionName(name))
    {
        // Not under the operation lock: the plugin may call actions of ours in turn.
        return runPluginAction(*plugin, actionParams, Origin::User);
    }
    if (const std::string plugin = json::stringOr(request.params, "plugin", ""); !plugin.empty())
    {
        // From the plugin host, for one plugin: only what plugins may call, and it waits for a
        // running operation instead of failing.
        if (domain::findPluginAction(name) == nullptr)
        {
            return fail(ErrorCode::AccessDenied, std::format("plugins cannot call '{}'", name));
        }
        const Origin origin =
            json::boolOr(request.params, "byUser", false) ? Origin::User : Origin::Automatic;
        log::info("plugin {} asks for {}", plugin, name);
        const std::scoped_lock lock(m_operation);
        const OperationMark mark(*this);
        return runAction(name, actionParams, origin);
    }
    return exclusive([&] { return runAction(name, actionParams, Origin::User); });
}

Result<Json> CoreServer::status()
{
    auto base = m_state->baseSnapshot();
    auto applied = m_state->appliedModules();
    auto history = m_state->history();
    auto needsRestore = m_engine->needsRestore();
    if (!base || !applied || !history || !needsRestore)
    {
        return fail(ErrorCode::Database, "cannot read state.db");
    }
    Json lastOperations = Json::array();
    for (std::size_t i = 0; i < history->size() && i < 5; ++i)
    {
        lastOperations.push_back({{"id", (*history)[i].id},
                                  {"label", (*history)[i].label},
                                  {"appliedAt", (*history)[i].appliedAt}});
    }
    Json safeMode = nullptr;
    if (m_safeMode != SafeModeReason::None)
    {
        safeMode = m_safeMode == SafeModeReason::Requested ? "requested" : "crashes";
    }
    Json schedule = nullptr;
    const std::size_t slideshows = rotation().size();
    const Resident* resident = m_resident.load();
    if (const auto current = this->schedule())
    {
        schedule = {{"lightAt", timeText(current->lightAt)}, {"darkAt", timeText(current->darkAt)}};
    }
    // The folders of the rice applied last and of the one before it (what rice.undo goes back to).
    const auto metaText = [this](std::string_view key) -> Json {
        auto value = m_state->meta(key);
        return value && *value && !(*value)->empty() ? Json(**value) : Json(nullptr);
    };
    Json rice{{"current", metaText(kRiceCurrentMeta)}, {"previous", metaText(kRicePreviousMeta)}};
    // Only a look: held while the rest of the reply is built, it turned a concurrent apply away as busy.
    bool busy = false;
    {
        const std::unique_lock probe(m_operation, std::try_to_lock);
        busy = !probe.owns_lock();
    }
    Json interrupted = nullptr;
    if (auto journal = m_state->openJournal(); journal && *journal)
    {
        interrupted = Json{{"operation", (*journal)->operation}, {"startedAt", (*journal)->startedAt}};
    }
    return Json{{"version", kVersion},
                {"dataDirectory", utf8Path(m_options.dataDirectory)},
                {"originalCapturedAt", *base ? Json((*base)->createdAt) : Json(nullptr)},
                {"managedModules", *applied},
                {"rice", std::move(rice)},
                {"needsRestore", *needsRestore},
                // Safe mode leaves an interrupted operation as it is (`rmw recover`).
                {"interrupted", std::move(interrupted)},
                {"stateReplaced", m_stateMovedTo ? Json(utf8Path(*m_stateMovedTo)) : Json(nullptr)},
                {"busy", busy},
                {"safeMode", std::move(safeMode)},
                {"schedule", std::move(schedule)},
                {"slideshows", slideshows},
                {"partsOff", partsOff()},
                {"bar", barStatus()},
                {"video", videoStatus()},
                {"tiler", tilerStatus()},
                {"resident", resident != nullptr ? resident->status() : Json(nullptr)},
                {"otherTools", platform::detectOtherCustomizers()},
                {"history", std::move(lastOperations)}};
}

Result<Json> CoreServer::validateRice(const Json& params)
{
    auto loaded = loadRice(params);
    if (!loaded)
    {
        return std::unexpected(std::move(loaded.error()));
    }
    return Json{{"ok", loaded->rice.has_value()},
                {"name", loaded->rice ? loaded->rice->meta.name : std::string()},
                {"diagnostics", diagnosticsJson(loaded->diagnostics)}};
}

Result<Json> CoreServer::runAction(std::string_view name, const Json& params, Origin origin)
{
    if (name == "rice.apply")
    {
        return applyRice(params, origin);
    }
    if (name == "restore.original")
    {
        return restore(params, true);
    }
    if (name == "appearance.toggle" || name == "appearance.dark" || name == "appearance.light")
    {
        return setAppearance(name, origin);
    }
    if (name == "bar.on" || name == "bar.off" || name == "bar.toggle")
    {
        return switchBar(name == "bar.off" || (name == "bar.toggle" && !barOff()));
    }
    if (name == "rice.undo")
    {
        if (const std::string own = json::stringOr(params, "path", ""); !own.empty())
        {
            // A plugin takes back a look it put on itself: what was changed since by the person stays.
            return takeBack(own);
        }
        // Back to how things were right before the last change, the core's own too (bars, live wallpaper,
        // schedule): v1.8 applied the previous rice again, and what it does not set stayed as the last one
        // left it. Undoing twice is still a toggle (the second undoes the first).
        if (auto history = m_state->history(); history && !history->empty())
        {
            return restore(Json{{"id", history->front().id}, {"force", false}}, false);
        }
        auto previous = m_state->meta(kRicePreviousMeta);
        if (!previous || !*previous || (*previous)->empty())
        {
            return fail(ErrorCode::NotFound, "no rice to go back to");
        }
        return applyRice(Json{{"path", **previous}}, origin);
    }
    if (name == "launch.app")
    {
        const std::string app = json::stringOr(params, "app", "");
        if (app.empty())
        {
            return fail(ErrorCode::InvalidArgument, "launch.app needs 'app' (mira apps lists them)");
        }
        if (auto launched = platform::launchApp(app); !launched)
        {
            return std::unexpected(std::move(launched.error()));
        }
        log::info("opened app {}", app);
        return Json{{"launched", app}};
    }
    if (name == "wallpaper.sound")
    {
        const bool muted = !wallpaperMuted();
        setWallpaperMuted(muted);
        return Json{{"muted", muted}};
    }
    if (name == "wallpaper.next")
    {
        const Json plan = rotation();
        if (plan.empty())
        {
            // One folder for every monitor (always so with a single one): Windows turns the pages itself.
            auto turned = platform::advanceDesktopSlideshow();
            if (!turned)
            {
                return std::unexpected(std::move(turned.error()));
            }
            return Json{{"turned", 1}};
        }
        for (const auto& [field, entry] : plan.items())
        {
            if (auto turned = turnPageLocked(field); !turned)
            {
                return std::unexpected(std::move(turned.error()));
            }
        }
        return Json{{"turned", plan.size()}};
    }
    return fail(ErrorCode::NotFound, std::format("unknown action '{}'", name));
}

Result<Json> CoreServer::takeBack(const std::string& folder)
{
    const auto current = m_state->meta(kRiceCurrentMeta);
    const auto loaded = loadRice(Json{{"path", folder}});
    if (!current || !*current || **current != folder || !loaded || !loaded->rice)
    {
        log::info("rice.undo: another look is on now: it stays");
        return Json{{"undone", false}};
    }
    const std::string label = std::format("Applied \"{}\"", loaded->rice->meta.name);
    if (const auto history = m_state->history())
    {
        const auto entry = std::ranges::find(*history, label, &engine::HistoryEntry::label); // newest first
        if (entry != history->end())
        {
            return restore(Json{{"id", entry->id}, {"force", false}}, false);
        }
    }
    return Json{{"undone", false}};
}

Result<Json> CoreServer::applyRice(const Json& params, Origin origin)
{
    auto loaded = loadRice(params);
    if (!loaded)
    {
        return std::unexpected(std::move(loaded.error()));
    }
    if (!loaded->rice)
    {
        return std::unexpected(std::move(loaded->rice.error()));
    }
    // The whole look; and what of it goes on now: without the parts the user switched off, or only the one
    // switched on again (part.set).
    const domain::Rice& whole = *loaded->rice;
    const std::string only = json::stringOr(params, "only", "");
    std::vector<std::string> leftOut = partsOff();
    std::erase(leftOut, only);
    domain::Rice rice = only.empty() ? domain::withoutParts(whole, leftOut) : domain::onlyPart(whole, only);
    // The values of the tweak plugins it requires go through the engine like any module.
    std::vector<std::string> tweakNotes;
    if (only.empty())
    {
        rice.tweaks = m_plugins->tweaksFor(whole, tweakNotes);
    }
    // The first apply captures "my original Windows": say if it was already customized.
    const auto base = m_state->baseSnapshot();
    const bool firstApply = base && !base->has_value();
    std::vector<std::string> others =
        firstApply ? platform::detectOtherCustomizers() : std::vector<std::string>{};
    // Taken at the first start instead: what was running then.
    std::optional<std::string> othersAtStart;
    if (auto noted = m_state->meta(kOriginalOthersMeta); noted && *noted && !(*noted)->empty())
    {
        othersAtStart = **noted;
    }

    // Slideshows Windows cannot play are turned by the core. Their pages go into the store now: the
    // plan waits in meta while the apply runs (its clean-up must see them) and becomes the plan only
    // once the apply worked — a crash in between must not leave the core turning pages of a rice that
    // was undone.
    std::optional<Json> rotationPlan;
    if (rice.wallpaper)
    {
        auto monitors = m_logic->topology.monitors();
        if (!monitors)
        {
            return std::unexpected(std::move(monitors.error()));
        }
        engine::StoreAssetSink pages(*m_store, loaded->folder);
        auto plan = modules::wallpaperRotation(*rice.wallpaper, *monitors, pages);
        if (!plan)
        {
            return std::unexpected(std::move(plan.error()));
        }
        rotationPlan = std::move(*plan);
        if (auto pending = m_state->setMeta(kRotationPendingMeta, json::dump(*rotationPlan)); !pending)
        {
            log::warn("cannot keep the slideshow plan: {}", pending.error().toString());
        }
    }
    const auto dropPending = [&] {
        if (rotationPlan)
        {
            [[maybe_unused]] auto dropped = m_state->setMeta(kRotationPendingMeta, std::nullopt);
        }
    };

    // Our bars put Windows' taskbar in auto-hide. One that does not, after one that did: as it was on the
    // first day.
    if (!rice.bars.empty() && barHidesTaskbar() && !(rice.taskbar && rice.taskbar->autohide) &&
        std::ranges::none_of(
            rice.bars, [](const domain::BarConfig& bar) { return domain::withStyle(bar).hideNativeTaskbar; }))
    {
        if (!rice.taskbar)
        {
            rice.taskbar.emplace();
        }
        rice.taskbar->autohide = originalAutoHide().value_or(false);
    }
    // A [wallpaper] that only says the color around the pictures leaves the pictures, and what plays, alone.
    const bool pictures = rice.wallpaper && (rice.wallpaper->layout == domain::WallpaperLayout::Span ||
                                             !rice.wallpaper->monitors.empty());

    // Mira's bars and the window look are the core's, not a module's: a rice of bars (or
    // [windows]) only still does something.
    const bool onScreen =
        only.empty() && (!whole.bars.empty() || !whole.widgets.empty() || whole.pet || whole.island);
    // One look goes, another comes: what changes one after another underneath is seen as one change.
    const auto veil = origin == Origin::User && only.empty() ? coverScreen(&rice) : nullptr;
    // (All that a look has may be switched off: it is the applied one all the same.)
    const bool bars = onScreen || !only.empty() || !leftOut.empty() ||
                      (rice.windows && !rice.windows->empty()) ||
                      (rice.icons && !rice.icons->machine.empty());
    // What is ours of it goes on with the last of what is Windows', in the same change, while Windows
    // finishes.
    std::vector<std::string> notes;
    bool isShown = false;
    const auto show = [&] {
        if (std::exchange(isShown, true))
        {
            return;
        }
        // What the rice asks of plugins.
        m_plugins->setRicePlugins(RicePlugins::of(whole));
        // (After the modules: what the person's own lock screen picture is, is written down by then.)
        const auto lock = only.empty() || only == "lockscreen" ? lockPlanAfter(whole, rice, loaded->folder)
                                                               : shownPlan().lock;
        if (only.empty() && (onScreen || barPlan() || lock))
        {
            // The custom taskbar, the widgets, the pet and the island: rmw-bar shows this plan (palette
            // resolved, skins applied, plugin widgets found), and follows the rice's file as its author edits
            // it. The parts that are off are in it too: switched on, they are there at once.
            if (auto plan = m_plugins->barPlan(whole))
            {
                bar::addAppIcons(*plan, whole, loaded->folder);
                plan->riceStamp = loaded->stamp;
                bar::Plan next = bar::after(shownPlan(), std::move(*plan), loaded->folder);
                next.lock = lock;
                restBuddy(false);
                writeBarPlan(next.bars.empty() && bar::isEmpty(next) ? std::nullopt
                                                                     : std::optional(bar::toJson(next)),
                             !whole.bars.empty());
                setBarSource(sourceOf(next));
            }
            else
            {
                notes.push_back(std::format("bar: {}", plan.error().message()));
            }
        }
        else if (only == "lockscreen" && (barPlan() || lock))
        {
            bar::Plan next = shownPlan(); // all the rest as it is
            next.lock = lock;
            writeBarPlan(next.bars.empty() && bar::isEmpty(next) ? std::nullopt
                                                                 : std::optional(bar::toJson(next)),
                         false);
        }
        if (pictures)
        {
            // Video wallpapers: rmw-wallpaper plays them over the fallback images the engine set.
            if (auto plan = videoPlanFor(rice, loaded->folder))
            {
                setVideoPlan(*plan);
            }
            else
            {
                setVideoPlan(std::nullopt); // the last rice's would play over this one's picture
                notes.push_back(std::format("video: {}", plan.error().message()));
            }
        }
        if (veil)
        {
            veil->lift(kLookSettles);
        }
    };
    auto report =
        origin == Origin::User
            ? m_engine->apply(rice, loaded->folder, bars,
                              only.empty() ? std::string() : std::format("Switched on: {}", only), show)
            : m_engine->applyAutomatic(rice, loaded->folder, std::format("Automatic: {}", rice.meta.name),
                                       bars, show);
    if (!report)
    {
        dropPending();
        return std::unexpected(std::move(report.error()));
    }
    show(); // nothing of Windows' own changed
    if (!shownPlan().lock)
    {
        giveLockScreenBack();
    }
    std::ranges::move(notes, std::back_inserter(report->warnings));
    if (rotationPlan)
    {
        if (pictures)
        {
            setRotation(*rotationPlan);
            rememberMonitors();
        }
        dropPending();
    }
    for (auto& note : tweakNotes)
    {
        report->warnings.push_back(std::move(note));
    }
    // Which rice to go back to (rice.undo).
    const std::string folderText = utf8Path(loaded->folder);
    if (auto current = m_state->meta(kRiceCurrentMeta); current && *current && **current != folderText)
    {
        [[maybe_unused]] auto saved = m_state->setMeta(kRicePreviousMeta, **current);
    }
    [[maybe_unused]] auto savedCurrent = m_state->setMeta(kRiceCurrentMeta, folderText);
    rememberApplied(whole, only);
    if (rice.windows)
    {
        // Other apps' windows: rmw-tiler paints them (a rice without [windows] leaves the look as is).
        setWindowLook(tiling::lookFromRice(*rice.windows, rice.palette, systemAccent()));
    }
    bool machineAsked = false;
    if (rice.icons && (rice.icons->pack || !rice.icons->machine.empty()))
    {
        bool allowed = false;
        {
            const std::scoped_lock lock(m_scheduleMutex);
            allowed = m_machineIconsAllowed;
        }
        if (!allowed && rice.icons->machine.empty())
        {
            // A pack does what it can without an administrator, and says nothing of the rest.
        }
        else if (!allowed)
        {
            report->warnings.emplace_back(
                "icons: the folder and drive icons of the whole PC are an advanced option: "
                "turn it on in Settings (it asks for administrator)");
        }
        else if (auto command = machineCommand(rice, loaded->folder, *m_store); !command)
        {
            report->warnings.push_back(std::format("icons: {}", command.error().message()));
        }
        else
        {
            runMachineHelper(*command);
            machineAsked = true;
            report->warnings.emplace_back(
                "icons: Windows asks for administrator to change the folder and drive icons of the whole PC");
        }
    }
    if (rice.appearance && rice.appearance->mode) // an accent alone does not end the schedule
    {
        // A scheduled rice keeps the core around to switch light/dark on time.
        setSchedule(rice.appearance->mode == domain::ThemeMode::Schedule
                        ? std::optional(rice.appearance->schedule.value_or(domain::AppearanceSchedule{}))
                        : std::nullopt);
    }
    if (othersAtStart && others.empty())
    {
        for (std::size_t from = 0; from <= othersAtStart->size();)
        {
            const auto comma = othersAtStart->find(", ", from);
            others.push_back(
                othersAtStart->substr(from, comma == std::string::npos ? std::string::npos : comma - from));
            from = comma == std::string::npos ? othersAtStart->size() + 1 : comma + 2;
        }
    }
    if (othersAtStart)
    {
        if (auto cleared = m_state->setMeta(kOriginalOthersMeta, std::nullopt); !cleared)
        {
            log::warn("cannot clear the note of other customizers: {}", cleared.error().toString());
        }
    }
    if (!others.empty())
    {
        std::string names;
        for (const auto& other : others)
        {
            names += (names.empty() ? "" : ", ") + other;
        }
        report->warnings.push_back(std::format("the original Windows was captured while {} {} active: it may "
                                               "already be customized, and {} may change the same settings",
                                               names, others.size() == 1 ? "was" : "were",
                                               others.size() == 1 ? "it" : "they"));
    }
    Json result = reportJson(*report);
    result["name"] = whole.meta.name;
    result["bars"] = rice.bars.size();
    Json notOn = Json::array(); // what the look has and the user keeps off
    for (const auto& part : leftOut)
    {
        if (only.empty() && domain::hasPart(whole, part))
        {
            notOn.push_back(part);
        }
    }
    result["partsOff"] = std::move(notOn);
    result["windowLook"] = rice.windows && !rice.windows->empty();
    result["machineIcons"] = machineAsked;
    return result;
}

Json CoreServer::switchBar(bool off)
{
    const bool hid = barHidesTaskbar();
    auto parts = partsOff();
    if (!off && std::erase(parts, "bar") > 0)
    {
        keepPartsOff(std::move(parts)); // on is on, whatever put it off
        bool switched = false;
        {
            const std::scoped_lock lock(m_scheduleMutex);
            switched = m_barOff;
        }
        if (switched)
        {
            setBarOff(false);
        }
        else if (const auto plan = barPlan())
        {
            writeBarPlan(plan, false);
        }
        notifyResident();
    }
    else
    {
        setBarOff(off);
    }
    taskbarFollows(hid, nullptr);
    return Json{{"bar", off ? "off" : "on"}};
}

Result<Json> CoreServer::switchPart(const std::string& part, bool on)
{
    const std::scoped_lock lock(m_operation);
    const OperationMark mark(*this);
    return setPart(Json{{"part", part}, {"on", on}});
}

Result<Json> CoreServer::setPart(const Json& params)
{
    const std::string id = json::stringOr(params, "part", "");
    const domain::LookPart* const part = domain::findLookPart(id);
    if (part == nullptr)
    {
        return fail(ErrorCode::InvalidArgument, std::format("a look has no part '{}'", id));
    }
    const bool on = json::boolOr(params, "on", true);
    auto off = partsOff();
    std::erase(off, id);
    if (!on)
    {
        off.push_back(id);
    }
    Json result = Json::object();
    if (std::ranges::find(bar::planParts(), id) != bar::planParts().end())
    {
        // Ours, on the screen: the plan says what shows.
        if (id == "bar" && on)
        {
            return Json{{"part", id}, {"on", on}, {"bar", switchBar(false)["bar"]}};
        }
        const bool hid = barHidesTaskbar();
        keepPartsOff(off);
        if (const auto plan = barPlan())
        {
            writeBarPlan(plan, false);
        }
        if (id == "bar")
        {
            taskbarFollows(hid, nullptr);
        }
        notifyResident();
    }
    else
    {
        const auto live = liveRice();
        auto loaded =
            on && live ? loadRice(Json{{"path", utf8Path(*live)}}) : Result<LoadedRice>(LoadedRice{});
        const bool has = loaded && loaded->rice && domain::hasPart(*loaded->rice, id);
        if (id == "windows")
        {
            if (!on)
            {
                setWindowLook(std::nullopt);
            }
            else if (has)
            {
                setWindowLook(
                    tiling::lookFromRice(*loaded->rice->windows, loaded->rice->palette, systemAccent()));
            }
        }
        else if (on && has)
        {
            auto applied = applyRice(Json{{"path", utf8Path(*live)}, {"only", id}}, Origin::User);
            if (!applied)
            {
                return applied;
            }
            result = std::move(*applied);
        }
        else if (const auto base = m_state->baseSnapshot(); !on && base && *base)
        {
            // As Windows had it on the first day (the snapshot is of before the first look).
            auto back = restore(Json{{"modules", Json::array({std::string(part->module)})},
                                     {"label", std::format("Switched off: {}", id)}},
                                true);
            if (!back)
            {
                return back;
            }
            result = std::move(*back);
        }
        // After it worked: what an undo of it brings back is the switch as it was.
        keepPartsOff(off);
        notifyResident();
    }
    result["part"] = id;
    result["on"] = on;
    return result;
}

Result<Json> CoreServer::setAppearance(std::string_view action, Origin origin)
{
    domain::ThemeMode mode = action == "appearance.dark" ? domain::ThemeMode::Dark : domain::ThemeMode::Light;
    if (action == "appearance.toggle")
    {
        // Flip whatever Windows shows now.
        auto now = runner().capture("appearance", {});
        if (!now)
        {
            return std::unexpected(std::move(now.error()));
        }
        // By the apps: Windows 10 comes with light apps and a dark taskbar, and "dark" is what is missing
        // there.
        mode =
            json::boolOr(now->state, "appsLight", true) ? domain::ThemeMode::Dark : domain::ThemeMode::Light;
    }
    // A schedule stays: this choice lasts until its next switch.
    domain::Rice rice;
    rice.meta.name = mode == domain::ThemeMode::Dark ? "Dark mode" : "Light mode";
    rice.appearance = domain::AppearanceConfig{};
    rice.appearance->mode = mode;
    auto report = origin == Origin::User ? m_engine->apply(rice, {})
                                         : m_engine->applyAutomatic(rice, {}, rice.meta.name);
    if (!report)
    {
        return std::unexpected(std::move(report.error()));
    }
    return reportJson(*report);
}

Result<Json> CoreServer::restore(const Json& params, bool original)
{
    // "Restore the original Windows" puts every field back, also one Windows or the person changed while a
    // rice was on: Windows itself rewrites the current theme, and the restore left the rice's look behind
    // (only `rmw restore --force` brought it back). Going back in the history still keeps what was changed.
    engine::RestoreOptions options{.force = json::boolOr(params, "force", original),
                                   .modules = {},
                                   .label = json::stringOr(params, "label", "")};
    if (const auto modules = params.find("modules"); modules != params.end() && modules->is_array())
    {
        for (const auto& module : *modules)
        {
            if (module.is_string())
            {
                options.modules.push_back(module.get<std::string>());
            }
        }
    }
    const bool all = original && options.modules.empty();
    const auto veil = options.modules.empty() ? coverScreen(nullptr) : nullptr;
    if (all)
    {
        [[maybe_unused]] auto pending = m_state->setMeta(kRestorePendingMeta, "1");
        restBuddy(true); // Windows as it was: without it too, until it is chosen again or a look goes on
    }
    auto report = original ? m_engine->restoreOriginal(options)
                           : m_engine->restoreHistory(json::intOr(params, "id", 0), options);
    // The original Windows: what is ours goes even when none of Windows' settings could come back.
    if (!report && !original)
    {
        return std::unexpected(std::move(report.error()));
    }
    bool hadLook = false;
    {
        const std::scoped_lock lock(m_scheduleMutex);
        hadLook = m_windowLook.has_value();
    }
    // A history entry brings back what the core had then (bars, live wallpaper, schedule...); the
    // original Windows, or an entry older than v1.8 that did not keep it, ends all of that.
    // Of some modules only: what goes with the others stays.
    const Json before = coreState();
    Json then = engine::coreAfterRestore(before, report && !original ? report->core : Json::object(),
                                         options.modules);
    // The lock screen came back, or has a picture the person chose since: no widgets are drawn over it.
    if (std::ranges::find(options.modules, "lockscreen") != options.modules.end() ||
        (report && std::ranges::any_of(report->skipped, [](const engine::SkippedField& skipped) {
             return skipped.module == "lockscreen" && skipped.field == "picture";
         })))
    {
        if (auto plan = bar::planFromJson(json::stringOr(then, "barPlan", "")); plan && plan->lock)
        {
            plan->lock.reset();
            then["barPlan"] =
                plan->bars.empty() && bar::isEmpty(*plan) ? Json(nullptr) : Json(bar::toJson(*plan));
        }
    }
    bringBack(then);
    if (!shownPlan().lock)
    {
        giveLockScreenBack();
    }
    else if (!original)
    {
        holdLockScreen();
    }
    if (all)
    {
        [[maybe_unused]] auto done = m_state->setMeta(kRestorePendingMeta, std::nullopt);
    }
    collectMachineJob();
    bool machineAsked = false;
    if (auto marked = m_state->meta(kMachineIconsMeta);
        marked && *marked && !json::boolOr(then, "machineIcons", false))
    {
        runMachineHelper(machine::Command{machine::Command::Kind::RestoreDefaults, {}});
        machineAsked = true;
        if (report)
        {
            report->warnings.emplace_back("icons: Windows asks for administrator to bring back the folder "
                                          "and drive icons of the whole PC");
        }
    }
    else if (const auto theirs = machineIconsOf(then, *m_store);
             marked && *marked && theirs && theirs != machineIconsOf(before, *m_store))
    {
        // From a look with icons of its own for the whole PC back to another one: that one's go on again.
        runMachineHelper(*theirs);
        machineAsked = true;
        if (report)
        {
            report->warnings.emplace_back(
                "icons: Windows asks for administrator to change the folder and drive icons of the whole PC");
        }
    }
    notifyResident();
    if (!report)
    {
        return std::unexpected(std::move(report.error()));
    }
    Json result = reportJson(*report);
    {
        const std::scoped_lock lock(m_scheduleMutex);
        result["windowLook"] = hadLook && !m_windowLook; // taken off other apps' windows
    }
    result["machineIcons"] = machineAsked;
    if (veil)
    {
        veil->lift(kLookSettles);
    }
    return result;
}

Result<Json> CoreServer::recoverInterrupted(const Json& params)
{
    const bool discard = json::boolOr(params, "discard", false);
    auto done = discard ? m_engine->discardJournal() : m_engine->recover();
    if (!done)
    {
        return std::unexpected(std::move(done.error()));
    }
    if (*done)
    {
        // An undone apply may have left its slideshow plan waiting, and its bars on.
        [[maybe_unused]] auto dropped = m_state->setMeta(kRotationPendingMeta, std::nullopt);
        if (const auto core = m_engine->takeInterruptedCore())
        {
            bringBack(*core);
        }
    }
    return Json{{"interrupted", *done},
                {"discarded", discard && *done},
                {"needsRestore", m_engine->needsRestore().value_or(false)}};
}

Json CoreServer::coreState() const
{
    Json core = Json::object();
    {
        const std::scoped_lock lock(m_scheduleMutex);
        const auto text = [](const std::optional<std::string>& value) {
            return value ? Json(*value) : Json(nullptr);
        };
        core["schedule"] = m_schedule ? Json(scheduleText(*m_schedule)) : Json(nullptr);
        core["rotation"] = m_rotation;
        core["barPlan"] = text(m_barPlan);
        core["barOff"] = m_barOff;
        core["partsOff"] = m_partsOff;
        core["barSource"] = m_barSource ? Json(utf8Path(*m_barSource)) : Json(nullptr);
        core["videoPlan"] = text(m_videoPlan);
        core["windowLook"] = m_windowLook ? Json(tiling::toJson(*m_windowLook)) : Json(nullptr);
    }
    auto current = m_state->meta(kRiceCurrentMeta);
    core["riceCurrent"] = current && *current ? Json(**current) : Json(nullptr);
    auto applied = m_state->meta(kRiceAppliedMeta);
    core["riceApplied"] = applied && *applied ? Json(**applied) : Json(nullptr);
    auto machine = m_state->meta(kMachineIconsMeta);
    core["machineIcons"] = machine && machine->has_value();
    return core;
}

void CoreServer::bringBack(const Json& core)
{
    const auto text = [&](std::string_view key) -> std::optional<std::string> {
        const Json value = json::memberOr(core, key, Json());
        return value.is_string() ? std::optional<std::string>(value.get<std::string>()) : std::nullopt;
    };
    const auto schedule = text("schedule");
    setSchedule(schedule ? parseScheduleText(*schedule) : std::nullopt);
    const Json rotation = json::memberOr(core, "rotation", Json::object());
    setRotation(rotation.is_object() ? rotation : Json::object());
    // The switches as they were then; the original Windows (nothing was kept) has them all on again.
    std::vector<std::string> off;
    if (const Json parts = json::memberOr(core, "partsOff", Json::array()); parts.is_array())
    {
        for (const auto& part : parts)
        {
            if (part.is_string() && domain::findLookPart(part.get<std::string>()) != nullptr)
            {
                off.push_back(part.get<std::string>());
            }
        }
    }
    keepPartsOff(std::move(off));
    // The switch before the bars it is of: they did not flash on their way off.
    setBarOff(json::boolOr(core, "barOff", false));
    writeBarPlan(text("barPlan"), false);
    std::optional<std::filesystem::path> source;
    if (const auto saved = text("barSource"))
    {
        if (auto wide = utf8To16(*saved))
        {
            source = std::filesystem::path(*wide);
        }
    }
    setBarSource(source);
    setVideoPlan(text("videoPlan"));
    std::optional<tiling::WindowLook> look;
    if (const auto saved = text("windowLook"))
    {
        if (auto parsed = tiling::parseLook(*saved))
        {
            look = std::move(*parsed);
        }
    }
    setWindowLook(look);
    // What that rice asked of plugins, read again from its folder (gone: none).
    const auto riceFolder = text("riceCurrent");
    RicePlugins plugins;
    if (riceFolder)
    {
        if (auto loaded = loadRice(Json{{"path", *riceFolder}}); loaded && loaded->rice)
        {
            plugins = RicePlugins::of(*loaded->rice);
        }
    }
    m_plugins->setRicePlugins(plugins);
    [[maybe_unused]] auto saved = m_state->setMeta(
        kRiceCurrentMeta, riceFolder ? std::optional<std::string_view>(*riceFolder) : std::nullopt);
    const auto applied = text("riceApplied");
    [[maybe_unused]] auto kept = m_state->setMeta(
        kRiceAppliedMeta, applied ? std::optional<std::string_view>(*applied) : std::nullopt);
}

Result<Json> CoreServer::monitors()
{
    auto list = m_logic->topology.monitors();
    if (!list)
    {
        return std::unexpected(std::move(list.error()));
    }
    Json monitors = Json::array();
    for (const auto& m : *list)
    {
        monitors.push_back({{"key", m.identityKey},
                            {"name", m.displayName},
                            {"primary", m.primary},
                            {"left", m.left},
                            {"top", m.top},
                            {"width", m.width()},
                            {"height", m.height()}});
    }
    return monitors;
}

engine::IModuleRunner& CoreServer::runner() noexcept
{
    if (m_systems)
    {
        return m_systems->runner;
    }
    return *m_helper;
}

Result<Json> CoreServer::inspect(const Json& params)
{
    const std::string module = json::stringOr(params, "module", "");
    if (m_logic->catalog.find(module) == nullptr)
    {
        return fail(ErrorCode::NotFound, std::format("unknown module '{}'", module));
    }
    auto captured = runner().capture(module, {});
    if (!captured)
    {
        return std::unexpected(std::move(captured.error()));
    }
    auto applied = m_state->applied(module);
    if (!applied)
    {
        return std::unexpected(std::move(applied.error()));
    }
    Json managed = Json::array();
    for (const auto& [field, value] : applied->items())
    {
        managed.push_back(field);
    }
    return Json{{"state", captured->state},
                {"fidelity", captured->fidelity == engine::Fidelity::Exact ? "exact" : "lossy"},
                {"reason", captured->lossyReason},
                {"managed", std::move(managed)}};
}

Result<Json> CoreServer::importRice(const Json& params) const
{
    auto archive = utf8To16(json::stringOr(params, "path", ""));
    if (!archive || archive->empty())
    {
        return fail(ErrorCode::InvalidArgument, "missing 'path' (the .rice file)");
    }
    auto unpacked =
        unpackInWorker(m_options.dataDirectory, std::filesystem::path(*archive), package::Kind::Rice);
    if (!unpacked)
    {
        return std::unexpected(std::move(unpacked.error()));
    }
    auto placed = placeRice(m_options.dataDirectory, *unpacked);
    if (!placed)
    {
        return std::unexpected(std::move(placed.error()));
    }
    return Json{{"path", utf16To8Lossy(placed->folder.native())},
                {"name", placed->name},
                {"files", unpacked->files},
                {"bytes", unpacked->bytes}};
}

Result<Json> CoreServer::exportRice(const Json& params)
{
    const std::string target = json::stringOr(params, "path", "");
    const std::string name = json::stringOr(params, "name", "My Windows");
    auto wideTarget = utf8To16(target);
    if (target.empty() || !wideTarget)
    {
        return fail(ErrorCode::InvalidArgument, "missing 'path' (the folder to create)");
    }
    const std::filesystem::path folder(*wideTarget);
    std::error_code ec;
    if (std::filesystem::exists(folder, ec) && !std::filesystem::is_empty(folder, ec))
    {
        return fail(ErrorCode::AlreadyExists, std::format("'{}' exists and is not empty", target));
    }

    // What Windows has now, module by module.
    modules::CapturedLook look;
    for (auto [module, slot] :
         {std::pair{"appearance", &look.appearance}, std::pair{"taskbar", &look.taskbar},
          std::pair{"cursors", &look.cursors}, std::pair{"sounds", &look.sounds},
          std::pair{"icons", &look.icons}, std::pair{"lockscreen", &look.lockscreen},
          std::pair{"wallpaper", &look.wallpaper}})
    {
        auto captured = runner().capture(module, {});
        if (!captured)
        {
            return std::unexpected(
                std::move(captured.error()).withContext(std::format("capture {}", module)));
        }
        *slot = std::move(captured->state);
    }
    // With widgets drawn on it, the lock screen's picture is the one under them: they go as what they are.
    const auto lock = shownPlan().lock;
    if (const auto drawn = m_state->meta(kLockDrawnMeta); lock && drawn && *drawn &&
                                                          look.lockscreen.contains("picture") &&
                                                          lockFileOn(look.lockscreen) == storedName(**drawn))
    {
        look.lockscreen.erase("picture");
        if (!lock->picture.empty())
        {
            look.lockscreen["picture"] = Json{{"spotlight", false}, {"file", utf8Path(lock->picture)}};
        }
    }
    auto monitors = m_logic->topology.monitors();
    if (!monitors)
    {
        return std::unexpected(std::move(monitors.error()));
    }
    look.monitors = std::move(*monitors);

    const auto extensionOf = [](std::string_view source) -> std::string {
        auto path = platform::expandEnvironment(source);
        if (!path)
        {
            return {};
        }
        // By content: TranscodedWallpaper has no extension, and a name can lie.
        return platform::sniffFileType(*path);
    };
    auto exported = modules::exportRice(name, look, extensionOf);
    if (!exported)
    {
        return std::unexpected(std::move(exported.error()));
    }

    Json notes = Json::array();
    for (const auto& note : exported->notes)
    {
        notes.push_back(note);
    }
    std::size_t copied = 0;
    // What is ours on the screen: Windows knows nothing of it.
    if (const auto live = liveRice())
    {
        auto applied = loadRice(Json{{"path", utf8Path(*live)}});
        domain::Diagnostics ignored;
        auto whole = domain::parseRice(exported->toml, ignored);
        if (applied && applied->rice && whole)
        {
            const auto off = partsOff(); // what is off is not on the screen
            domain::Rice now = *applied->rice;
            // Parts that stayed from a rice before it: as they are on the screen.
            const bar::Plan shown = shownPlan();
            const std::string here = utf8Path(*live);
            if (shown.sources.bars != here)
            {
                now.bars = shown.bars;
            }
            if (shown.sources.widgets != here)
            {
                now.widgets = shown.widgets;
            }
            if (shown.sources.pet != here)
            {
                now.pet = shown.pet;
            }
            if (shown.sources.island != here)
            {
                now.island = shown.island;
            }
            if (lock && !(whole->lockscreen && whole->lockscreen->spotlight == true))
            {
                if (!whole->lockscreen)
                {
                    whole->lockscreen.emplace();
                }
                whole->lockscreen->side = lock->side;
                for (const auto& widget : lock->widgets)
                {
                    whole->lockscreen->widgets.push_back(widget.kind);
                }
            }
            const auto files = modules::addOwnLook(*whole, domain::withoutParts(std::move(now), off));
            for (const std::string& file : files)
            {
                const auto relative = utf8To16(file);
                const std::filesystem::path from =
                    relative ? *live / std::filesystem::path(*relative) : std::filesystem::path();
                if (!relative || !std::filesystem::is_regular_file(from, ec))
                {
                    notes.push_back(std::format("{}: not a file; left out", file));
                    continue;
                }
                const std::filesystem::path to = folder / std::filesystem::path(*relative);
                std::filesystem::create_directories(to.parent_path(), ec);
                const auto dot = file.rfind('.');
                if (auto copy = platform::copyHashed(
                        from, to,
                        engine::assetSizeLimit(dot == std::string::npos
                                                   ? std::string_view()
                                                   : std::string_view(file).substr(dot + 1)));
                    !copy)
                {
                    notes.push_back(std::format("{}: {}", file, copy.error().message()));
                    continue;
                }
                ++copied;
            }
            // Pointers we draw need no files.
            if (whole->cursors && whole->cursors->style)
            {
                std::erase_if(exported->files,
                              [](const auto& file) { return file.relative.starts_with("assets/cursors/"); });
            }
            // Nor do the sounds we make: the rice's own came with it, above.
            if (whole->sounds && whole->sounds->pack)
            {
                std::erase_if(exported->files,
                              [](const auto& file) { return file.relative.starts_with("assets/sounds/"); });
            }
            const auto head = exported->toml.find("schema");
            exported->toml =
                exported->toml.substr(0, head == std::string::npos ? 0 : head) + domain::writeRice(*whole);
        }
    }
    for (const auto& file : exported->files)
    {
        auto source = platform::expandEnvironment(file.source);
        auto relative = utf8To16(file.relative);
        if (!source || !relative)
        {
            notes.push_back(std::format("{}: unreadable path", file.relative));
            continue;
        }
        const std::filesystem::path destination = folder / std::filesystem::path(*relative);
        std::filesystem::create_directories(destination.parent_path(), ec);
        const auto dot = file.relative.rfind('.');
        const std::string_view extension =
            dot == std::string::npos ? std::string_view{} : std::string_view(file.relative).substr(dot + 1);
        auto copy = platform::copyHashed(*source, destination, engine::assetSizeLimit(extension));
        if (!copy)
        {
            notes.push_back(std::format("{}: {}", file.relative, copy.error().message()));
            continue;
        }
        ++copied;
    }
    const auto* bytes = reinterpret_cast<const std::byte*>(exported->toml.data());
    if (auto written =
            platform::writeFileAtomic(folder / L"rice.toml", std::span(bytes, exported->toml.size()));
        !written)
    {
        return std::unexpected(std::move(written.error()));
    }

    // Read it back as any rice would be: what we wrote must be valid.
    domain::Diagnostics diagnostics;
    const auto check = domain::parseRice(exported->toml, diagnostics);
    return Json{{"path", target},
                {"files", copied},
                {"valid", check.has_value()},
                {"diagnostics", diagnosticsJson(diagnostics)},
                {"notes", std::move(notes)}};
}

Result<Json> CoreServer::autostart(const Json& params, bool change)
{
    auto self = platform::currentExecutable();
    if (!self)
    {
        return std::unexpected(std::move(self.error()));
    }
    if (change)
    {
        const bool enabled = json::boolOr(params, "enabled", false);
        if (auto set = platform::setAutostart(enabled, *self); !set)
        {
            return std::unexpected(std::move(set.error()));
        }
        log::info("start with Windows: {}", enabled ? "on" : "off");
    }
    auto state = platform::autostartState(*self);
    if (!state)
    {
        return std::unexpected(std::move(state.error()));
    }
    return Json{{"enabled", state->registered && state->current},
                {"registered", state->registered},
                {"current", state->current},
                {"disabledByUser", state->disabledByUser},
                {"command", utf16To8Lossy(state->command)}};
}

// ---- plugins (docs/12) ----------------------------------------------------------------------------

Result<Json> CoreServer::hostCall(std::string_view method, const Json& params,
                                  std::chrono::milliseconds timeout)
{
    auto self = platform::currentExecutable();
    if (!self || m_controlPipe.empty())
    {
        return fail(ErrorCode::Unsupported, "plugins are not available");
    }
    auto connection = platform::connectPipe(m_controlPipe, 2s, self->parent_path() / L"rmw-plugin-host.exe");
    if (!connection)
    {
        return fail(ErrorCode::Unsupported, "the plugin host is not running (no plugin with a script is on)");
    }
    if (auto sent = connection->send(ipc::requestText(1, method, params), kSendTimeout); !sent)
    {
        return std::unexpected(std::move(sent.error()));
    }
    auto text = connection->receive(timeout);
    if (!text)
    {
        return std::unexpected(std::move(text.error()));
    }
    auto response = ipc::parseResponse(*text);
    if (!response)
    {
        return std::unexpected(std::move(response.error()));
    }
    if (response->error)
    {
        return std::unexpected(ipc::fromRpcError(*response->error));
    }
    return response->result;
}

Result<Json> CoreServer::runPluginAction(const domain::PluginActionName& action, const Json& args,
                                         Origin origin)
{
    log::info("action {}:{}", action.plugin, action.action);
    return hostCall("plugin.action",
                    Json{{"plugin", action.plugin},
                         {"action", action.action},
                         {"args", args.is_object() ? args : Json::object()},
                         {"byUser", origin == Origin::User}},
                    15s);
}

void CoreServer::pluginsChanged()
{
    // The bars show plugin widgets from the plan: read the rice again for new folders or settings.
    if (barPlan())
    {
        if (auto reloaded = reloadBars(); !reloaded)
        {
            log::warn("bar: {}", reloaded.error().toString());
        }
    }
    notifyResident();
}

Result<Json> CoreServer::pluginMethod(const ipc::Request& request)
{
    const std::string& method = request.method;
    const std::string id = json::stringOr(request.params, "id", "");
    if (method == "plugin.list")
    {
        Json running = Json::object();
        if (auto status = hostCall("status", Json::object(), 5s))
        {
            for (const auto& plugin : json::memberOr(*status, "plugins", Json::array()))
            {
                running[json::stringOr(plugin, "id", "")] = plugin;
            }
            for (const auto& [plugin, reason] : json::memberOr(*status, "errors", Json::object()).items())
            {
                running[plugin]["error"] = reason;
            }
        }
        // The widgets the bar could not show (BarApp::writePluginProblems).
        Json undrawn = Json::object();
        if (const auto bytes = platform::readFileLimited(m_options.dataDirectory / L"bar" / L"plugins.json",
                                                         std::uint64_t{64} << 10);
            bytes && shownPlan().bars.size() > 0)
        {
            if (auto read = json::parse(
                    std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
                read && read->is_object())
            {
                undrawn = std::move(*read);
            }
        }
        Json list = Json::array();
        for (const auto& entry : m_plugins->list())
        {
            Json item = entry.toJson();
            if (const std::string why = json::stringOr(undrawn, entry.id, ""); !why.empty())
            {
                item["undrawn"] = why;
            }
            if (const auto found = running.find(entry.id); found != running.end())
            {
                item["host"] = *found;
            }
            list.push_back(std::move(item));
        }
        return list;
    }
    if (method == "plugin.status")
    {
        return hostCall("status", Json::object(), 5s);
    }
    if (method == "plugin.report")
    {
        // From the host: a plugin failed too often in it (errors, time, memory).
        const std::string plugin = json::stringOr(request.params, "plugin", "");
        if (!domain::isValidPackageId(plugin))
        {
            return fail(ErrorCode::InvalidArgument, "invalid plugin id");
        }
        m_plugins->disable(plugin, json::stringOr(request.params, "reason", "failed too often"));
        pluginStopped(plugin);
        return Json{{"ok", true}};
    }
    Result<PluginEntry> entry = fail(ErrorCode::NotFound, std::format("unknown method '{}'", method));
    if (method == "plugin.approve")
    {
        // The settings window sends the permissions it showed: no more than those are approved.
        std::optional<domain::PluginPermissions> shown;
        if (const Json asked = json::memberOr(request.params, "permissions", Json()); !asked.is_null())
        {
            auto read = plugins::permissionsFromJson(asked);
            if (!read)
            {
                return std::unexpected(std::move(read.error()).withContext("permissions"));
            }
            shown = std::move(*read);
        }
        entry = m_plugins->approve(id, shown);
    }
    else if (method == "plugin.enable" || method == "plugin.disable")
    {
        entry = m_plugins->setEnabled(id, method == "plugin.enable");
    }
    else if (method == "plugin.retry")
    {
        entry = m_plugins->retry(id);
        if (!entry)
        {
            return std::unexpected(std::move(entry.error()));
        }
        pluginsChanged();
        // The plan has it again; a host that runs is told to start it now, whatever its files were before.
        auto answer = hostCall("plugin.retry", Json{{"plugin", id}}, 5s);
        return answer ? *answer : entry->toJson();
    }
    else if (method == "plugin.dev")
    {
        if (json::boolOr(request.params, "stop", false))
        {
            if (auto removed = m_plugins->removeDev(id); !removed)
            {
                return std::unexpected(std::move(removed.error()));
            }
            pluginsChanged();
            return Json{{"ok", true}};
        }
        auto folder = utf8To16(json::stringOr(request.params, "path", ""));
        if (!folder || folder->empty())
        {
            return fail(ErrorCode::InvalidArgument, "missing 'path' (the plugin's folder)");
        }
        entry = m_plugins->addDev(std::filesystem::path(*folder));
        // The developer saw the permissions (the CLI shows them and asks): approve them.
        if (entry && entry->needsApproval() && json::boolOr(request.params, "approve", false))
        {
            entry = m_plugins->approve(entry->id);
        }
    }
    else if (method == "plugin.install")
    {
        auto source = utf8To16(json::stringOr(request.params, "path", ""));
        if (!source || source->empty())
        {
            return fail(ErrorCode::InvalidArgument, "missing 'path' (the plugin's folder or .rmwp)");
        }
        std::filesystem::path folder(*source);
        std::error_code ec;
        std::optional<core::Unpacked> unpacked;
        if (std::filesystem::is_regular_file(folder, ec))
        {
            // A .rmwp: unpacked and checked by the import worker first (docs/06 §4).
            auto worker = core::unpackInWorker(m_options.dataDirectory, folder, package::Kind::Plugin);
            if (!worker)
            {
                return std::unexpected(std::move(worker.error()));
            }
            unpacked = std::move(*worker);
            folder = unpacked->folder;
        }
        entry = m_plugins->install(folder);
        if (unpacked)
        {
            std::filesystem::remove_all(unpacked->folder, ec);
        }
        if (entry && entry->needsApproval() && json::boolOr(request.params, "approve", false))
        {
            entry = m_plugins->approve(entry->id);
        }
    }
    else if (method == "plugin.remove")
    {
        if (auto removed = m_plugins->remove(id); !removed)
        {
            return std::unexpected(std::move(removed.error()));
        }
        pluginsChanged();
        return Json{{"ok", true}};
    }
    if (!entry)
    {
        return std::unexpected(std::move(entry.error()));
    }
    pluginsChanged();
    return entry->toJson();
}

Result<void> CoreServer::startPluginHost()
{
    if (!m_supervisor)
    {
        return fail(ErrorCode::Unsupported, "no worker supervisor");
    }
    auto self = platform::currentExecutable();
    if (!self)
    {
        return std::unexpected(std::move(self.error()));
    }
    platform::WorkerSpec spec;
    spec.name = std::string(kPluginWorker);
    spec.executable = self->parent_path() / L"rmw-plugin-host.exe";
    spec.arguments = std::format(
        L"--data {} --bridge {} --control {}", platform::quoteArgument(m_options.dataDirectory.native()),
        platform::quoteArgument(m_bridgePipe), platform::quoteArgument(m_controlPipe));
    if (m_blame != nullptr)
    {
        spec.arguments += std::format(L" --blame {}", reinterpret_cast<std::uintptr_t>(m_blame));
        spec.inheritHandles.push_back(m_blame);
    }
    spec.memoryLimitBytes = kPluginHostMemoryLimit;
    // A script's own time is limited in the host; this is for a PC so busy that nothing of it runs.
    spec.hangAfter = std::chrono::milliseconds(8000);
    spec.startGrace = std::chrono::milliseconds(10'000);
    spec.endsWithCore = true;
    // Plugin code never starts programs. No UI restrictions on the job: any of them hides the other
    // processes' windows, and windows.list needs them (the Luau sandbox is the boundary there).
    spec.noChildProcesses = true;
    log::info("starting the plugin host");
    return m_supervisor->start(std::move(spec));
}

void CoreServer::syncPluginHost()
{
    plugins::HostPlan plan;
    if (m_safeMode == SafeModeReason::None && m_plugins)
    {
        std::optional<bar::Plan> bars;
        if (const auto text = barPlan(); text && !barOff())
        {
            if (auto parsed = bar::planFromJson(*text))
            {
                bars = std::move(*parsed);
            }
        }
        plan = m_plugins->hostPlan(bars);
    }
    m_pluginsWanted = !plan.plugins.empty();
    const std::string text = plugins::toJson(plan);
    const auto file = m_options.dataDirectory / L"plugin-host" / L"plan.json";
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    if (auto current = platform::readFileLimited(file, std::uint64_t{1} << 20);
        !current || std::string_view(reinterpret_cast<const char*>(current->data()), current->size()) != text)
    {
        if (auto written = platform::writeFileAtomic(file, std::as_bytes(std::span(text))); !written)
        {
            log::error("plugins: cannot write the host's plan: {}", written.error().toString());
        }
    }
    if (!m_supervisor)
    {
        return;
    }
    bool running = false;
    for (const auto& worker : m_supervisor->status())
    {
        if (worker.name == kPluginWorker)
        {
            running = worker.running || (!worker.disabled && worker.restarts > 0);
        }
    }
    if (plan.plugins.empty())
    {
        if (m_hostPlan)
        {
            [[maybe_unused]] auto stopped = hostCall("stop", Json::object(), 2s); // saves plugin storage
            m_supervisor->stop(kPluginWorker);
            m_hostPlan.reset();
        }
        return;
    }
    // A running host follows the plan file itself; a new plan restarts one that gave up.
    if (m_hostPlan && (running || *m_hostPlan == text))
    {
        m_hostPlan = text;
        return;
    }
    if (auto started = startPluginHost(); !started)
    {
        log::error("the plugin host did not start: {}", started.error().toString());
    }
    m_hostPlan = text;
}

void CoreServer::onPluginHostFailure(const platform::WorkerEvent& event)
{
    if (event.kind != platform::WorkerEventKind::Failed || m_blame == nullptr)
    {
        return;
    }
    std::string blamed;
    if (auto* record = static_cast<plugins::BlameRecord*>(
            MapViewOfFile(m_blame, FILE_MAP_WRITE, 0, 0, sizeof(plugins::BlameRecord))))
    {
        blamed.assign(record->plugin.data(), strnlen(record->plugin.data(), record->plugin.size()));
        record->plugin[0] = '\0';
        UnmapViewOfFile(record);
    }
    if (!domain::isValidPackageId(blamed))
    {
        log::warn("the plugin host ended (failure {}) with no plugin running",
                  static_cast<int>(event.failure));
        return;
    }
    log::warn("the plugin host ended (failure {}) while {} ran", static_cast<int>(event.failure), blamed);
    const auto now = std::chrono::steady_clock::now();
    bool disable = false;
    {
        const std::scoped_lock lock(m_blameMutex);
        auto& times = m_blames[blamed];
        times.push_back(now);
        while (!times.empty() && now - times.front() > kBlameWindow)
        {
            times.pop_front();
        }
        disable = static_cast<int>(times.size()) >= kBlamesToDisable;
        if (disable)
        {
            times.clear();
        }
    }
    if (disable)
    {
        m_plugins->disable(blamed, "it brought the plugin host down twice (hung or out of memory)");
        pluginStopped(blamed); // and the next host runs without it
    }
}

} // namespace rmw::core
