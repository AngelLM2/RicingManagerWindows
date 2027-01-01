#pragma once

#include "UpdateWorker.hpp"

#include "rmw/base/Error.hpp"
#include "rmw/domain/Settings.hpp"
#include "rmw/ipc/JsonRpc.hpp"
#include "rmw/platform/MessageWindow.hpp"
#include "rmw/updates/Updates.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <random>
#include <string>
#include <thread>

namespace rmw::core
{

class CoreServer;

// Its timers on the core's window.
inline constexpr std::uint32_t kUpdateCheckTimer = 40;
inline constexpr std::uint32_t kUpdateInstallTimer = 41;

// New versions of the app (ADR-0031): looks for one about once a day, keeps its setup, and starts it when
// settings.toml [updates] and the moment allow it, or when the person asks. The setup stops this core,
// replaces the programs and starts the new core, which finds in state.json what was going on.
//
// Lives on the window thread; the worker and the setup are waited for on a thread of its own. A failure is
// a line in the log and another try later, never a window.
class Updater
{
public:
    struct Listener
    {
        std::function<void()> changed;                                      // the menu and the status follow
        std::function<void(const std::string& version, bool itself)> ready; // to be told to the person
        std::function<void(const std::string& version)> arrived;            // this version came by itself
    };

    Updater(CoreServer& core, platform::MessageWindow& window, Listener listener);
    ~Updater() = default; // the thread is told to stop and joined; a setup that runs goes on
    Updater(const Updater&) = delete;
    Updater& operator=(const Updater&) = delete;
    Updater(Updater&&) = delete;
    Updater& operator=(Updater&&) = delete;

    // Window thread.
    void start();
    void setMode(domain::UpdateMode mode);
    void onCheckTimer();
    void onInstallTimer();
    void onClockJump(); // the PC slept, or its clock moved
    // The person asked.
    [[nodiscard]] Result<void> look();
    [[nodiscard]] Result<void> install();
    void later(); // not now: told again another day
    // The setup that waits ("" when none does, or it is being installed).
    [[nodiscard]] std::string ready() const;
    [[nodiscard]] bool busy() const noexcept { return m_doing != Doing::Nothing; }

    // Any thread: {"state", "version", "mode"}.
    [[nodiscard]] ipc::Json status() const;

private:
    enum class Doing
    {
        Nothing,
        Looking,
        Installing,
    };

    // Nothing by itself in safe mode, nor for a copy the setup did not install.
    [[nodiscard]] bool works() const noexcept;
    void startLooking(bool asked);
    void looked(const Look& look, bool asked);
    void installEnded(const std::string& why);
    void armCheck();
    void armInstall();
    [[nodiscard]] updates::Moment moment(bool signIn) const;
    [[nodiscard]] std::filesystem::path setupOf(const std::string& version) const;
    [[nodiscard]] Result<void> save() const;
    void saveOrSay() const;
    void removeOldSetups() const;
    void publish();
    void tell();

    CoreServer* m_core;
    platform::MessageWindow* m_window;
    Listener m_listener;
    domain::UpdateMode m_mode = domain::UpdateMode::Auto;
    bool m_started = false;
    bool m_installed = false; // this copy is the one the setup put here, with its own data folder
    bool m_asked = false;     // the look that runs was asked for by the person
    bool m_failed = false;    // the last look did not work
    int m_failures = 0;       // looks in a row that did not
    Doing m_doing = Doing::Nothing;
    updates::State m_state;
    std::chrono::system_clock::time_point m_installDue; // when the install timer should fire
    std::mt19937 m_random{std::random_device{}()};

    mutable std::mutex m_statusMutex;
    ipc::Json m_status = ipc::Json::object();
    std::atomic<bool> m_downloading{false};
    std::jthread m_thread; // last: stops first
};

} // namespace rmw::core
