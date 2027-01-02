#include "Updater.hpp"

#include "CoreServer.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/base/Version.hpp"
#include "rmw/platform/FileSystem.hpp"
#include "rmw/platform/Pipe.hpp"
#include "rmw/platform/Process.hpp"
#include "rmw/platform/Updates.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cwchar>
#include <exception>
#include <format>
#include <span>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace rmw::core
{
namespace
{

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using domain::UpdateMode;
using ipc::Json;

// Where the setup says it put the programs (the AppId of installer\Mira.iss).
constexpr const wchar_t* kUninstallKey =
    LR"(Software\Microsoft\Windows\CurrentVersion\Uninstall\{6B1E3C2A-8F4D-4E7B-9A51-2D7C0F3E9B84}_is1)";
// Silent, and it starts the core again however it ends (/RELAUNCH, our own).
constexpr std::wstring_view kSetupArguments =
    L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /RELAUNCH=1 /LOG=\"{}\"";
// It stops this core within seconds; one still at it after this will not.
constexpr auto kSetupPatience = 15min;
constexpr auto kPoll = 250ms;
constexpr auto kTestCheck = 5s;
constexpr auto kLate = 1min; // a timer this late waited for a PC that slept

std::int64_t now() noexcept
{
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// A build folder, or a copy with a data folder of its own, is not what the setup would replace and start.
bool installedCopy(const fs::path& dataDirectory)
{
    std::wstring folder(1024, L'\0');
    auto bytes = static_cast<DWORD>(folder.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, kUninstallKey, L"InstallLocation", RRF_RT_REG_SZ, nullptr,
                     folder.data(), &bytes) != ERROR_SUCCESS)
    {
        return false;
    }
    folder.resize(wcsnlen(folder.c_str(), folder.size()));
    const auto self = platform::currentExecutable();
    const auto standard = platform::defaultDataDirectory();
    std::error_code ec;
    return self && standard && fs::equivalent(folder, self->parent_path(), ec) && !ec &&
           fs::equivalent(*standard, dataDirectory, ec) && !ec;
}

} // namespace

Updater::Updater(CoreServer& core, platform::MessageWindow& window, Listener listener)
    : m_core(&core)
    , m_window(&window)
    , m_listener(std::move(listener))
{
}

bool Updater::works() const noexcept
{
    return m_started && m_installed && m_core->safeMode() == SafeModeReason::None;
}

fs::path Updater::setupOf(const std::string& version) const
{
    const auto parsed = domain::SemVer::parse(version);
    return updatesFolder(m_core->dataDirectory()) /
           fs::path(utf8To16Lossy(parsed ? updates::installerName(*parsed) : std::string("none")));
}

void Updater::start()
{
    m_started = true;
    m_installed = installedCopy(m_core->dataDirectory());
    if (!m_installed)
    {
        log::info("updates: this copy was not installed by the setup; it does not update itself");
        publish();
        return;
    }
    const fs::path file = updatesFolder(m_core->dataDirectory()) / L"state.json";
    if (const auto bytes = platform::readFileLimited(file, limits::kUpdateStateMaxBytes))
    {
        m_state = updates::parseState(
            std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()));
    }
    const updates::State before = m_state;
    const std::string tried = m_state.installing;
    bool arrived = false;
    if (const auto current = domain::SemVer::parse(kVersion))
    {
        arrived = updates::settleAfterStart(m_state, *current, now());
    }
    if (!tried.empty() && !arrived)
    {
        log::warn("updates: the setup of version {} did not finish ({} time(s)); updates\\setup.log says why",
                  tried, m_state.failures);
    }
    std::error_code ec;
    if (!m_state.version.empty() && !fs::exists(setupOf(m_state.version), ec))
    {
        m_state.version.clear();
        m_state.sha256.clear();
        m_state.checkedAt = 0; // brought again at the next look
    }
    if (m_state != before)
    {
        saveOrSay();
    }
    removeOldSetups();
    publish();
    if (arrived)
    {
        log::info("updates: this is version {}, which came by itself", kVersion);
        m_listener.arrived(std::string(kVersion));
    }
    armCheck();
    // A setup that waited from the last session goes on now, before the person is in the middle of something.
    if (works() && m_mode == UpdateMode::Auto && m_core->startedWithSession() &&
        updates::installWait(m_state, now()) == 0s && updates::isCalm(moment(true)))
    {
        if (auto installing = install(); !installing)
        {
            log::warn("updates: {}", installing.error().toString());
        }
        return;
    }
    armInstall();
    if (works() && m_mode != UpdateMode::Off && updates::worthTelling(m_state, now()))
    {
        tell();
    }
}

void Updater::setMode(UpdateMode mode)
{
    if (mode == m_mode && m_started)
    {
        return;
    }
    m_mode = mode;
    if (!m_started)
    {
        return;
    }
    log::info("updates: {}", domain::toString(mode));
    if (mode == UpdateMode::Off && m_doing == Doing::Looking && !m_asked)
    {
        m_thread.request_stop(); // nothing more is asked of the internet, a download half way neither
    }
    publish();
    armCheck();
    armInstall();
}

// ---- looking for a version --------------------------------------------------------------------------

void Updater::armCheck()
{
    m_window->killTimer(kUpdateCheckTimer);
    if (!works() || m_mode == UpdateMode::Off || m_doing != Doing::Nothing)
    {
        return;
    }
    std::uniform_real_distribution<double> spread(0.0, 1.0);
    std::chrono::seconds wait = updates::nextCheck(m_state, now(), m_failures, spread(m_random));
    if (updateSource().isLocal() && m_state.checkedAt == 0 && m_failures == 0)
    {
        wait = kTestCheck;
    }
    m_window->setTimer(kUpdateCheckTimer, wait);
}

void Updater::onCheckTimer()
{
    if (works() && m_mode != UpdateMode::Off && m_doing == Doing::Nothing)
    {
        startLooking(false);
    }
}

void Updater::onClockJump()
{
    if (m_doing == Doing::Nothing)
    {
        armCheck();
        armInstall();
    }
}

Result<void> Updater::look()
{
    if (!m_installed)
    {
        return fail(ErrorCode::Unsupported, "this copy was not installed by the setup");
    }
    if (m_doing == Doing::Installing)
    {
        return fail(ErrorCode::Busy, "the new version is being installed");
    }
    if (m_doing == Doing::Nothing)
    {
        startLooking(true);
    }
    return {};
}

void Updater::startLooking(bool asked)
{
    m_window->killTimer(kUpdateCheckTimer);
    m_window->killTimer(kUpdateInstallTimer); // the setup that waits may be replaced by a newer one
    m_downloading = false;
    m_asked = asked;
    m_doing = Doing::Looking;
    try
    {
        m_thread = std::jthread([this, asked, data = m_core->dataDirectory()](const std::stop_token& stop) {
            Look look;
            try
            {
                look = lookInWorker(data, asked, stop, [this] { m_downloading = true; });
            }
            catch (const std::exception& e)
            {
                look.error = e.what();
            }
            m_window->post([this, look = std::move(look), asked] { looked(look, asked); });
        });
    }
    catch (const std::system_error& e)
    {
        looked({.result = LookResult::Failed, .version = {}, .sha256 = {}, .error = e.what()}, asked);
        return;
    }
    publish();
}

void Updater::looked(const Look& look, bool asked)
{
    m_doing = Doing::Nothing;
    m_downloading = false;
    m_failed = false;
    bool worth = false;
    switch (look.result)
    {
    case LookResult::Newest:
        m_failures = 0;
        m_state.checkedAt = now();
        // Also when a version that was offered was taken back: its setup does not go on.
        m_state.version.clear();
        m_state.sha256.clear();
        break;
    case LookResult::Ready:
        m_failures = 0;
        m_state.checkedAt = now();
        m_state.version = look.version;
        m_state.sha256 = look.sha256;
        // Not to somebody who is looking at the answer.
        worth = !asked && updates::worthTelling(m_state, now());
        if (asked)
        {
            later();
        }
        break;
    case LookResult::Failed:
        log::info("updates: the look did not work: {}", look.error);
        m_failed = true;
        ++m_failures;
        break;
    case LookResult::Later:
        ++m_failures;
        break;
    case LookResult::Stopped:
        break;
    }
    saveOrSay();
    removeOldSetups();
    publish();
    if (worth)
    {
        tell();
    }
    armCheck();
    armInstall();
}

// Whatever the person chose: what comes by itself is seen too, and may be wanted now.
void Updater::tell()
{
    m_listener.ready(m_state.version, m_mode == UpdateMode::Auto && !updates::givenUp(m_state));
    later();
    saveOrSay();
}

void Updater::later()
{
    m_state.told = m_state.version;
    m_state.toldAt = now();
}

// ---- installing it -----------------------------------------------------------------------------------

updates::Moment Updater::moment(bool signIn) const
{
    const platform::PersonState person = platform::personState();
    constexpr std::array<std::wstring_view, 2> kWindow = {L"rmw-settings.exe", L"rmw-files.exe"};
    const auto self = platform::currentExecutable();
    return {.signIn = signIn,
            .idle = person.idle,
            .fullScreen = person.fullScreen,
            .lowBattery = person.lowBattery,
            .changing = m_core->ownChangesSettling(),
            .windowOpen = self && !platform::processesFromFolder(self->parent_path(), kWindow).empty()};
}

void Updater::armInstall()
{
    m_window->killTimer(kUpdateInstallTimer);
    if (!works() || m_mode != UpdateMode::Auto || m_doing != Doing::Nothing)
    {
        return;
    }
    if (const auto wait = updates::installWait(m_state, now()))
    {
        const std::chrono::seconds until = std::max(*wait, updates::askAgainIn(moment(false)));
        m_installDue = std::chrono::system_clock::now() + until;
        m_window->setTimer(kUpdateInstallTimer, until);
    }
}

void Updater::onInstallTimer()
{
    if (!works() || m_mode != UpdateMode::Auto || m_doing != Doing::Nothing)
    {
        return;
    }
    // Just awake, the last key is hours old, and the person who opened the lid is right here.
    const bool late = std::chrono::system_clock::now() > m_installDue + kLate;
    if (!late && updates::installWait(m_state, now()) == 0s && updates::isCalm(moment(false)))
    {
        const auto installing = install();
        if (installing)
        {
            return;
        }
        log::warn("updates: {}", installing.error().toString());
    }
    armInstall();
}

Result<void> Updater::install()
{
    if (m_doing != Doing::Nothing)
    {
        return fail(ErrorCode::Busy, "a new version is already on its way");
    }
    if (!m_installed || m_state.version.empty())
    {
        return fail(ErrorCode::NotFound, "no new version is ready");
    }
    if (m_core->ownChangesSettling())
    {
        return fail(ErrorCode::Busy, "a look is still changing; try again in a moment");
    }
    // On the disk before the setup starts: without it, the next core would not know this one was tried, and
    // a setup that fails would be started again for ever.
    m_state.installing = m_state.version;
    if (auto saved = save(); !saved)
    {
        m_state.installing.clear();
        return saved;
    }
    m_window->killTimer(kUpdateCheckTimer);
    m_window->killTimer(kUpdateInstallTimer);
    m_doing = Doing::Installing;
    log::info("updates: installing version {}", m_state.version);
    const std::wstring logFile = (updatesFolder(m_core->dataDirectory()) / L"setup.log").native();
    try
    {
        m_thread = std::jthread([this, setup = setupOf(m_state.version), sha256 = m_state.sha256,
                                 arguments = std::vformat(kSetupArguments, std::make_wformat_args(logFile))](
                                    const std::stop_token& stop) {
            std::string why = "it took too long";
            try
            {
                const auto started =
                    platform::startVerified(setup, sha256, limits::kUpdateInstallerMaxBytes, arguments);
                if (!started)
                {
                    why = started.error().toString();
                }
                const auto deadline = std::chrono::steady_clock::now() + kSetupPatience;
                while (started && std::chrono::steady_clock::now() < deadline)
                {
                    if (stop.stop_requested())
                    {
                        return; // as it should be: the setup stopped this core, and goes on alone
                    }
                    if (const auto code = started->wait(kPoll))
                    {
                        why = std::format("the setup ended with {} and left this version running", *code);
                        break;
                    }
                }
            }
            catch (const std::exception& e)
            {
                why = e.what();
            }
            m_window->post([this, why] { installEnded(why); });
        });
    }
    catch (const std::system_error& e)
    {
        installEnded(e.what());
        return fail(ErrorCode::System, e.what());
    }
    publish();
    return {};
}

void Updater::installEnded(const std::string& why)
{
    log::warn("updates: version {} was not installed: {}", m_state.installing, why);
    m_doing = Doing::Nothing;
    updates::noteFailure(m_state, m_state.installing, now());
    m_state.installing.clear();
    // What is on the disk may be what is wrong: looked at again (and brought again when it does not match).
    m_state.checkedAt = 0;
    saveOrSay();
    publish();
    armCheck();
    armInstall();
}

// ---- what is kept ------------------------------------------------------------------------------------

std::string Updater::ready() const
{
    return m_doing == Doing::Installing ? std::string() : m_state.version;
}

Result<void> Updater::save() const
{
    const fs::path folder = updatesFolder(m_core->dataDirectory());
    std::error_code ec;
    fs::create_directories(folder, ec);
    const std::string text = updates::stateText(m_state);
    return platform::writeFileAtomic(folder / L"state.json", std::as_bytes(std::span(text)));
}

void Updater::saveOrSay() const
{
    if (auto saved = save(); !saved)
    {
        log::warn("updates: {}", saved.error().toString());
    }
}

// Every setup but the one that waits, and halves of one. (The one that just ran may still be ending: it goes
// at the next look.)
void Updater::removeOldSetups() const
{
    const fs::path keep = m_state.version.empty() ? fs::path() : setupOf(m_state.version).filename();
    std::error_code ec;
    std::vector<fs::path> old;
    for (fs::directory_iterator entry(updatesFolder(m_core->dataDirectory()), ec), end; !ec && entry != end;
         entry.increment(ec))
    {
        const fs::path name = entry->path().filename();
        if ((name.native().starts_with(L"Mira-") || name.native().starts_with(L"RicingManager-")) && name != keep)
        {
            old.push_back(entry->path());
        }
    }
    for (const fs::path& file : old)
    {
        fs::remove(file, ec);
    }
}

void Updater::publish()
{
    const char* state = !m_started || !m_installed     ? "unavailable"
                        : m_doing == Doing::Installing ? "installing"
                        : m_doing == Doing::Looking    ? "looking"
                        : !m_state.version.empty()     ? (updates::givenUp(m_state) ? "available" : "ready")
                        : m_failed                     ? "failed"
                        : m_state.checkedAt > 0        ? "newest"
                                                       : "unknown";
    {
        const std::scoped_lock lock(m_statusMutex);
        m_status = Json{{"state", state}, {"version", m_state.version}, {"mode", domain::toString(m_mode)}};
    }
    m_listener.changed();
}

Json Updater::status() const
{
    Json status;
    {
        const std::scoped_lock lock(m_statusMutex);
        status = m_status;
    }
    if (m_downloading)
    {
        status["state"] = "downloading";
    }
    return status;
}

} // namespace rmw::core
