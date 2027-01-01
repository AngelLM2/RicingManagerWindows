#pragma once

#include "rmw/bar/Plan.hpp"
#include "rmw/base/Error.hpp"
#include "rmw/ipc/JsonRpc.hpp"
#include "rmw/platform/MessageWindow.hpp"
#include "rmw/study/Discord.hpp"
#include "rmw/study/Journal.hpp"
#include "rmw/study/Timer.hpp"
#include "rmw/study/Toggl.hpp"

#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace rmw::core
{

// Its timers on the core's window.
inline constexpr std::uint32_t kStudyTimer = 44;  // the phase ends
inline constexpr std::uint32_t kStudySeen = 45;   // a focus that runs is noted, for when the PC goes off
inline constexpr std::uint32_t kStudySend = 46;   // Toggl is tried again

// The study timer (docs/22-estudo.md): focus and rest, the person's subjects and what they studied, told to
// Toggl Track and shown in Discord when they connect them. What it knows is in <data>\study.json, theirs; the
// key of Toggl is in Windows' vault.
//
// Lives on the window thread. What waits for others is on two threads of its own, which sleep while there is
// nothing to say: no focus, no Discord, and neither wakes the PC.
class Study
{
public:
    struct Listener
    {
        std::function<void()> changed; // what the bar shows of it (now())
        // Something ended, and there may be nobody looking at a bar: to be said and heard.
        std::function<void(const study::Event& event, bool quiet)> over;
    };

    Study(std::filesystem::path dataDirectory, platform::MessageWindow& window, Listener listener);
    ~Study(); // tells Discord goodbye
    Study(const Study&) = delete;
    Study& operator=(const Study&) = delete;
    Study(Study&&) = delete;
    Study& operator=(Study&&) = delete;

    // Window thread.
    void start(bool portuguese);
    void setLanguage(bool portuguese);
    void onTimer(std::uint32_t id);
    void onSuspending(); // what runs is held: nobody studies with the PC closed
    void onClockJump();
    void close(); // the core stops: as it is, written down

    // For the settings window: all of it, and what the connections say. Never the key.
    [[nodiscard]] ipc::Json report() const;
    // {"what": "focus"|"pause"|"resume"|"toggle"|"skip"|"stop"|"add"|"rename"|"paint"|"link"|"remove"|
    //  "lengths"|"goal"|"sound"|"discord"|"app"|"connect"|"disconnect"|"projects", ...}
    [[nodiscard]] Result<ipc::Json> act(const ipc::Json& asked);
    // For the bar's plan; nothing while it was never used.
    [[nodiscard]] std::optional<bar::StudyNow> now() const;
    // It has something to do while nobody asks: the core stays.
    [[nodiscard]] bool busy() const noexcept;

private:
    struct Asked // of Toggl
    {
        enum class What : std::uint8_t
        {
            Connect, // with the key that came
            Projects,
            Send,
        };
        What what = What::Send;
        std::string key; // Connect
        std::optional<study::toggl::Account> account;
        study::Stretch stretch;
        std::int64_t project = 0;
    };

    void follow(const study::Events& events);
    void arm();
    void tell();       // the bar
    void tellDiscord();
    void keep();       // study.json
    void keepNow();    // study-now.json: small, and written often
    void send();       // the next stretch Toggl has not heard of
    void ask(Asked asked);
    void answered(const Asked& asked, study::toggl::Answer answer, const std::string& body, study::toggl::Step step,
                  bool sent);
    void togglLoop(const std::stop_token& stop);
    void discordLoop(const std::stop_token& stop);

    std::filesystem::path m_file;
    std::filesystem::path m_nowFile;
    platform::MessageWindow* m_window;
    Listener m_listener;
    bool m_portuguese = false;
    bool m_started = false;

    study::Timer m_timer;
    study::Journal m_journal;
    study::discord::Settings m_discord;
    std::string m_app;        // Discord's number of the application, when it is the person's own
    int m_goal = 0;           // minutes a day; 0: none
    bool m_sound = true;
    std::string m_subject;    // the last one chosen
    study::Seconds m_began = 0; // the phase that runs, or this session of the program

    std::optional<study::toggl::Account> m_account;
    bool m_connecting = false;
    bool m_sending = false;
    int m_failures = 0;
    std::string m_trouble; // of Toggl: "", "key", "full", "away"

    // Toggl's thread: one thing at a time.
    std::mutex m_togglMutex;
    std::condition_variable_any m_togglWake;
    std::optional<Asked> m_asked;

    // Discord's: what it should show now.
    mutable std::mutex m_discordMutex;
    void* m_discordWake = nullptr; // HANDLE
    std::optional<study::discord::Activity> m_activity;
    std::string m_shownApp;
    bool m_showing = false; // Discord is there, and took it

    std::jthread m_togglThread; // last: they stop first
    std::jthread m_discordThread;
};

} // namespace rmw::core
