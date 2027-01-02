#include "Study.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/base/Log.hpp"
#include "rmw/json/Json.hpp"
#include "rmw/platform/FileSystem.hpp"
#include "rmw/platform/Web.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <span>
#include <utility>

namespace rmw::core
{
namespace
{

using namespace std::chrono_literals;
using ipc::Json;
using study::Event;
using study::Phase;
using study::Seconds;
using study::Sent;

constexpr std::string_view kVaultKey = "Toggl";
constexpr std::size_t kMostKept = std::size_t{4} << 20;
constexpr std::size_t kMostAnswer = std::size_t{2} << 20;
constexpr auto kSeenEvery = 60s;
constexpr DWORD kLookForDiscord = 30'000;     // while there is something to show
constexpr DWORD kListenToDiscord = 60'000;
constexpr auto kPipeTime = 4s;
constexpr int kDiscordPipes = 10;
// The application Discord knows Mira by: a public number, not a secret.
constexpr std::string_view kDiscordApp = "1588750500449493094";

Seconds clockNow() noexcept
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

// Of the local clock, now: seconds to add to UTC.
Seconds localOffset() noexcept
{
    SYSTEMTIME local{};
    SYSTEMTIME utc{};
    GetLocalTime(&local);
    GetSystemTime(&utc);
    FILETIME a{};
    FILETIME b{};
    if (SystemTimeToFileTime(&local, &a) == FALSE || SystemTimeToFileTime(&utc, &b) == FALSE)
    {
        return 0;
    }
    const auto number = [](const FILETIME& time) {
        return static_cast<std::int64_t>((static_cast<std::uint64_t>(time.dwHighDateTime) << 32U) | time.dwLowDateTime);
    };
    // (Read one after the other: to the nearest quarter of an hour, as every zone is.)
    const std::int64_t seconds = (number(a) - number(b)) / 10'000'000;
    constexpr std::int64_t kQuarter = 900;
    return ((seconds + (seconds >= 0 ? kQuarter / 2 : -kQuarter / 2)) / kQuarter) * kQuarter;
}

std::optional<Json> readKept(const std::filesystem::path& file)
{
    std::error_code ec;
    if (!std::filesystem::exists(file, ec))
    {
        return std::nullopt;
    }
    const auto bytes = platform::readFileLimited(file, kMostKept);
    if (!bytes)
    {
        log::warn("study: {}", bytes.error().toString());
        return std::nullopt;
    }
    auto read = json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()),
                            {.maxBytes = kMostKept, .maxDepth = 8, .maxElements = 200'000});
    if (!read || !read->is_object())
    {
        // Theirs: not written over before it is put aside.
        log::warn("study: {} does not read; kept as .broken", file.filename().string());
        std::filesystem::rename(file, std::filesystem::path(file).concat(L".broken"), ec);
        return std::nullopt;
    }
    return std::move(*read);
}

void write(const std::filesystem::path& file, const Json& what, platform::Durability durability)
{
    const std::string text = json::dump(what);
    if (auto written = platform::writeFileAtomic(file, std::as_bytes(std::span(text)), durability); !written)
    {
        log::warn("study: {}", written.error().toString());
    }
}

Json lengthsToJson(const study::Lengths& lengths)
{
    return {{"focus", lengths.focus},
            {"rest", lengths.rest},
            {"longRest", lengths.longRest},
            {"rounds", lengths.rounds},
            {"restsByItself", lengths.restsByItself},
            {"focusesByItself", lengths.focusesByItself}};
}

study::Lengths lengthsFrom(const Json& kept, study::Lengths otherwise)
{
    if (kept.is_object())
    {
        const auto number = [&](std::string_view key, int known) {
            return static_cast<int>(std::clamp<std::int64_t>(json::intOr(kept, key, known), 0, 10'000));
        };
        otherwise.focus = number("focus", otherwise.focus);
        otherwise.rest = number("rest", otherwise.rest);
        otherwise.longRest = number("longRest", otherwise.longRest);
        otherwise.rounds = number("rounds", otherwise.rounds);
        otherwise.restsByItself = json::boolOr(kept, "restsByItself", otherwise.restsByItself);
        otherwise.focusesByItself = json::boolOr(kept, "focusesByItself", otherwise.focusesByItself);
    }
    return study::sane(otherwise);
}

} // namespace

Study::Study(std::filesystem::path dataDirectory, platform::MessageWindow& window, Listener listener)
    : m_file(dataDirectory / L"study.json")
    , m_nowFile(dataDirectory / L"study-now.json")
    , m_window(&window)
    , m_listener(std::move(listener))
    , m_discordWake(CreateEventW(nullptr, FALSE, FALSE, nullptr))
{
}

Study::~Study()
{
    m_togglThread.request_stop();
    m_discordThread.request_stop();
    if (m_discordWake != nullptr)
    {
        SetEvent(m_discordWake);
    }
    m_togglWake.notify_all();
    m_togglThread = {};
    m_discordThread = {};
    if (m_discordWake != nullptr)
    {
        CloseHandle(m_discordWake);
    }
}

void Study::start(bool portuguese)
{
    m_portuguese = portuguese;
    m_discord = study::discord::defaults(portuguese);
    const Seconds now = clockNow();
    m_began = now;
    if (const auto kept = readKept(m_file))
    {
        m_journal = study::Journal::fromJson(*kept);
        m_timer.set(lengthsFrom(json::memberOr(*kept, "lengths", Json()), {}));
        m_discord = study::discord::settingsFrom(json::memberOr(*kept, "discord", Json()), m_discord);
        m_app = json::stringOr(*kept, "app", "");
        m_goal = static_cast<int>(std::clamp<std::int64_t>(json::intOr(*kept, "goal", 0), 0, 24 * 60));
        m_sound = json::boolOr(*kept, "sound", true);
        m_subject = json::stringOr(*kept, "subject", "");
        if (const Json account = json::memberOr(*kept, "toggl", Json()); account.is_object())
        {
            study::toggl::Account read;
            read.name = json::stringOr(account, "name", "");
            read.workspace = json::intOr(account, "workspace", 0);
            const Json projects = json::memberOr(account, "projects", Json::array());
            for (const Json& one : projects.is_array() ? projects : Json::array())
            {
                if (one.is_object())
                {
                    read.projects.push_back({json::intOr(one, "id", 0), json::intOr(one, "workspace", 0),
                                             json::stringOr(one, "name", "")});
                }
            }
            if (read.workspace > 0)
            {
                m_account = std::move(read);
            }
        }
    }
    m_started = true;
    if (const auto kept = readKept(m_nowFile))
    {
        follow(m_timer.restore(json::memberOr(*kept, "timer", Json()), json::intOr(*kept, "seen", 0), now));
    }
    if (!m_journal.stretches().empty() || !m_journal.subjects().empty())
    {
        keepNow(); // how much there is so far, for the plugins that grow with it
    }
    arm();
    send();
    tell();
}

void Study::setLanguage(bool portuguese)
{
    if (std::exchange(m_portuguese, portuguese) == portuguese || !m_started)
    {
        return;
    }
    // Words nobody changed follow the language.
    const auto was = study::discord::defaults(!portuguese);
    const auto now = study::discord::defaults(portuguese);
    for (const auto card : {&study::discord::Settings::focus, &study::discord::Settings::rest, &study::discord::Settings::other})
    {
        if ((m_discord.*card).first == (was.*card).first && (m_discord.*card).second == (was.*card).second)
        {
            (m_discord.*card).first = (now.*card).first;
            (m_discord.*card).second = (now.*card).second;
        }
    }
    tellDiscord();
}

void Study::onTimer(std::uint32_t id)
{
    if (id == kStudySend)
    {
        send();
        return;
    }
    if (id == kStudySeen)
    {
        keepNow();
        if (m_timer.since())
        {
            m_window->setTimer(kStudySeen, kSeenEvery);
        }
        return;
    }
    follow(m_timer.tick(clockNow()));
    arm();
    tell();
}

void Study::onSuspending()
{
    if (m_timer.since())
    {
        follow(m_timer.pause(clockNow()));
        arm();
        tell();
    }
}

void Study::onClockJump()
{
    onTimer(kStudyTimer);
}

void Study::close()
{
    if (m_started)
    {
        keep();
        keepNow();
    }
}

void Study::follow(const study::Events& events)
{
    if (events.empty())
    {
        return;
    }
    for (const Event& event : events)
    {
        switch (event.kind)
        {
        case Event::Kind::FocusBegan:
            m_began = event.start;
            m_journal.began(event, m_account.has_value());
            break;
        case Event::Kind::FocusEnded:
            m_journal.ended(event);
            break;
        case Event::Kind::RestBegan:
            m_began = event.start;
            break;
        case Event::Kind::Stopped:
            m_began = event.start;
            break;
        case Event::Kind::RoundDone:
        case Event::Kind::RestOver:
            break;
        }
    }
    // Only the last thing that ended is said, and not one that ended while nobody was there.
    const auto over = std::ranges::find_if(events.rbegin(), events.rend(), [](const Event& event) {
        return event.kind == Event::Kind::RoundDone || event.kind == Event::Kind::RestOver;
    });
    if (over != events.rend() && clockNow() - over->end < 90)
    {
        m_listener.over(*over, !m_sound);
    }
    keep();
    send();
}

void Study::arm()
{
    m_window->killTimer(kStudyTimer);
    if (const auto due = m_timer.due())
    {
        const Seconds left = std::clamp<Seconds>(*due - clockNow(), 0, 24 * 3'600);
        m_window->setTimer(kStudyTimer, std::chrono::seconds(left) + 150ms);
    }
    m_window->killTimer(kStudySeen);
    if (m_timer.since())
    {
        m_window->setTimer(kStudySeen, kSeenEvery);
    }
    keepNow();
}

void Study::tell()
{
    m_listener.changed();
    tellDiscord();
}

void Study::tellDiscord()
{
    study::discord::Moment moment;
    const Seconds now = clockNow();
    const study::Subject* subject = m_journal.subject(m_timer.subject());
    moment.phase = m_timer.phase();
    moment.runs = m_timer.due().has_value();
    moment.subject = subject != nullptr ? subject->name : std::string();
    moment.today = m_discord.on ? m_journal.summary(now, localOffset()).today : 0;
    moment.round = m_timer.round() + (m_timer.phase() == Phase::Focus ? 1 : 0);
    moment.began = m_began;
    moment.ends = m_timer.due().value_or(0);
    moment.portuguese = m_portuguese;
    auto activity = study::discord::activityFor(m_discord, moment);
    const std::string app = m_app.empty() ? std::string(kDiscordApp) : m_app;
    if (!study::discord::looksLikeApp(app))
    {
        activity.reset(); // there is nobody to say it as
    }
    {
        const std::scoped_lock lock(m_discordMutex);
        if (m_activity == activity && m_shownApp == app)
        {
            return;
        }
        m_activity = activity;
        m_shownApp = app;
    }
    if (activity && !m_discordThread.joinable())
    {
        m_discordThread = std::jthread([this](const std::stop_token& stop) { discordLoop(stop); });
    }
    SetEvent(m_discordWake);
}

void Study::keep()
{
    Json kept = m_journal.toJson();
    kept["lengths"] = lengthsToJson(m_timer.lengths());
    kept["discord"] = study::discord::toJson(m_discord);
    kept["app"] = m_app;
    kept["goal"] = m_goal;
    kept["sound"] = m_sound;
    kept["subject"] = m_subject;
    if (m_account)
    {
        Json projects = Json::array();
        for (const auto& one : m_account->projects)
        {
            projects.push_back({{"id", one.id}, {"workspace", one.workspace}, {"name", one.name}});
        }
        kept["toggl"] = {
            {"name", m_account->name}, {"workspace", m_account->workspace}, {"projects", std::move(projects)}};
    }
    write(m_file, kept, platform::Durability::Flushed);
}

void Study::keepNow()
{
    const Seconds clock = clockNow();
    const study::Summary summary = m_journal.summary(clock, localOffset());
    // (How much and not of what: it is what the plugins that ask for "study" read.)
    write(m_nowFile,
          {{"timer", m_timer.toJson()},
           {"seen", clock},
           {"totals",
            {{"all", summary.all},
             {"today", summary.today},
             {"streak", summary.streak},
             {"phase", study::toString(m_timer.phase())},
             {"runs", m_timer.due().has_value()}}}},
          platform::Durability::Cached);
}

// ---- for the others

ipc::Json Study::report() const
{
    const Seconds now = clockNow();
    const study::Summary summary = m_journal.summary(now, localOffset());
    Json subjects = Json::array();
    for (const auto& one : m_journal.subjects())
    {
        subjects.push_back(
            {{"id", one.id}, {"name", one.name}, {"color", one.color.toHex()}, {"project", one.project}});
    }
    Json shares = Json::array();
    for (const auto& one : summary.shares)
    {
        shares.push_back({{"subject", one.subject}, {"name", one.name}, {"seconds", one.seconds}});
    }
    Json toggl = {{"connected", m_account.has_value()}, {"busy", m_connecting}, {"trouble", m_trouble}};
    if (m_account)
    {
        toggl["name"] = m_account->name;
        toggl["waiting"] = m_journal.waiting().has_value();
        Json projects = Json::array();
        for (const auto& one : m_account->projects)
        {
            if (one.workspace == m_account->workspace)
            {
                projects.push_back({{"id", one.id}, {"name", one.name}});
            }
        }
        toggl["projects"] = std::move(projects);
    }
    bool showing = false;
    {
        const std::scoped_lock lock(m_discordMutex);
        showing = m_showing;
    }
    Json discord = study::discord::toJson(m_discord);
    discord["showing"] = showing;
    discord["app"] = m_app;
    discord["needsApp"] = kDiscordApp.empty();
    return {{"timer",
             {{"phase", study::toString(m_timer.phase())},
              {"held", m_timer.held()},
              {"waits", m_timer.waits()},
              {"ends", m_timer.due().value_or(0)},
              {"left", m_timer.left(now)},
              {"whole", m_timer.whole()},
              {"round", m_timer.round()},
              {"subject", m_timer.phase() == Phase::Idle ? m_subject : m_timer.subject()}}},
            {"lengths", lengthsToJson(m_timer.lengths())},
            {"subjects", std::move(subjects)},
            {"today", summary.today},
            {"week", summary.week},
            {"streak", summary.streak},
            {"shares", std::move(shares)},
            {"goal", m_goal},
            {"sound", m_sound},
            {"toggl", std::move(toggl)},
            {"discord", std::move(discord)}};
}

std::optional<bar::StudyNow> Study::now() const
{
    if (!m_started || (m_timer.phase() == Phase::Idle && m_journal.subjects().empty() && m_journal.stretches().empty()))
    {
        return std::nullopt;
    }
    const Seconds clock = clockNow();
    const study::Summary summary = m_journal.summary(clock, localOffset());
    const std::string& id = m_timer.phase() == Phase::Idle ? m_subject : m_timer.subject();
    bar::StudyNow now;
    now.phase = study::toString(m_timer.phase());
    now.held = m_timer.held();
    now.waits = m_timer.waits();
    now.ends = m_timer.due().value_or(0);
    now.left = m_timer.left(clock);
    now.whole = m_timer.whole();
    now.round = m_timer.round();
    now.rounds = m_timer.lengths().rounds;
    now.subject = id;
    // (While a focus runs, what it adds is counted by who shows it.)
    now.today = summary.today - (m_timer.since() ? std::max<Seconds>(0, clock - *m_timer.since()) : 0);
    now.all = summary.all - (m_timer.since() ? std::max<Seconds>(0, clock - *m_timer.since()) : 0);
    now.since = m_timer.since().value_or(0);
    now.goal = m_goal * 60;
    now.streak = summary.streak;
    now.week = summary.week;
    for (const auto& one : m_journal.subjects())
    {
        now.subjects.push_back({one.id, one.name, one.color});
    }
    return now;
}

bool Study::busy() const noexcept
{
    return m_timer.phase() != Phase::Idle || (m_discord.on && m_discord.other.shown) ||
           (m_account.has_value() && m_journal.waiting().has_value());
}

Result<ipc::Json> Study::act(const ipc::Json& asked)
{
    const std::string what = json::stringOr(asked, "what", "");
    const std::string subject = json::stringOr(asked, "subject", "");
    const std::string name = json::stringOr(asked, "name", "");
    const Seconds now = clockNow();
    const auto unknown = [] { return fail(ErrorCode::NotFound, "there is no such subject"); };
    if (what == "focus" || (what == "toggle" && m_timer.phase() == Phase::Idle))
    {
        // By its name too: from the command line, or a new one said as it begins.
        std::string id = subject.empty() && !name.empty() ? m_journal.add(name) : subject;
        if (id.empty() && m_journal.subject(m_subject) != nullptr && !json::boolOr(asked, "none", false))
        {
            id = m_subject;
        }
        if (!id.empty() && m_journal.subject(id) == nullptr)
        {
            return unknown();
        }
        m_subject = id;
        follow(m_timer.focus(id, now));
    }
    else if (what == "toggle")
    {
        follow(m_timer.due() ? m_timer.pause(now) : m_timer.resume(now));
    }
    else if (what == "pause")
    {
        follow(m_timer.pause(now));
    }
    else if (what == "resume")
    {
        follow(m_timer.resume(now));
    }
    else if (what == "skip")
    {
        follow(m_timer.skip(now));
    }
    else if (what == "stop")
    {
        follow(m_timer.stop(now));
    }
    else if (what == "add")
    {
        const std::string id = m_journal.add(name);
        if (id.empty())
        {
            return fail(ErrorCode::InvalidArgument, "a subject needs a name, and there is a most of them");
        }
        if (m_timer.phase() == Phase::Idle)
        {
            m_subject = id;
        }
    }
    else if (what == "rename")
    {
        if (!m_journal.rename(subject, name))
        {
            return fail(ErrorCode::AlreadyExists, "another subject has that name");
        }
    }
    else if (what == "paint")
    {
        const auto color = domain::Color::parse(json::stringOr(asked, "color", ""));
        if (!color || !m_journal.paint(subject, *color))
        {
            return unknown();
        }
    }
    else if (what == "link")
    {
        if (!m_journal.link(subject, json::intOr(asked, "project", 0)))
        {
            return unknown();
        }
    }
    else if (what == "remove")
    {
        if (!m_journal.remove(subject))
        {
            return unknown();
        }
    }
    else if (what == "choose")
    {
        if (!subject.empty() && m_journal.subject(subject) == nullptr)
        {
            return unknown();
        }
        m_subject = subject;
        if (m_timer.phase() == Phase::Focus && !m_timer.waits())
        {
            const bool held = m_timer.held();
            follow(m_timer.focus(subject, now));
            if (held)
            {
                follow(m_timer.pause(now));
            }
        }
    }
    else if (what == "lengths")
    {
        m_timer.set(lengthsFrom(asked, m_timer.lengths()));
    }
    else if (what == "goal")
    {
        m_goal = static_cast<int>(std::clamp<std::int64_t>(json::intOr(asked, "minutes", 0), 0, 24 * 60));
    }
    else if (what == "sound")
    {
        m_sound = json::boolOr(asked, "on", true);
    }
    else if (what == "discord")
    {
        m_discord = study::discord::settingsFrom(asked, m_discord);
    }
    else if (what == "app")
    {
        const std::string app = json::stringOr(asked, "app", "");
        if (!app.empty() && !study::discord::looksLikeApp(app))
        {
            return fail(ErrorCode::InvalidArgument, "that is not the number of an application of Discord");
        }
        m_app = app;
    }
    else if (what == "connect")
    {
        std::string key = json::stringOr(asked, "key", "");
        std::erase_if(key, [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; });
        if (!study::toggl::looksLikeKey(key))
        {
            platform::wipe(key);
            return fail(ErrorCode::InvalidArgument, "that is not a key of Toggl");
        }
        m_connecting = true;
        m_trouble.clear();
        Asked question;
        question.what = Asked::What::Connect;
        question.key = key;
        platform::wipe(key);
        ask(std::move(question));
        return report();
    }
    else if (what == "disconnect")
    {
        platform::dropSecret(kVaultKey);
        m_account.reset();
        m_trouble.clear();
        m_journal.forgetToggl();
        m_window->killTimer(kStudySend);
    }
    else if (what == "projects")
    {
        if (m_account)
        {
            m_connecting = true;
            Asked question;
            question.what = Asked::What::Projects;
            ask(std::move(question));
        }
        return report();
    }
    else
    {
        return fail(ErrorCode::InvalidArgument, std::format("the study timer cannot '{}'", what));
    }
    keep();
    arm();
    tell();
    return report();
}

// ---- Toggl

void Study::send()
{
    if (!m_started || !m_account || m_sending || m_connecting || m_trouble == "key")
    {
        return;
    }
    const auto place = m_journal.waiting();
    if (!place)
    {
        return;
    }
    const study::Stretch& stretch = m_journal.stretches()[*place];
    // (A wrong click is not told: what has just begun waits to see whether it stays.)
    constexpr Seconds kSure = 20;
    const Seconds age = clockNow() - stretch.start;
    if (stretch.end == 0 && stretch.sent == Sent::Waits && age >= 0 && age < kSure)
    {
        m_window->setTimer(kStudySend, std::chrono::seconds(kSure - age));
        return;
    }
    const study::Subject* subject = m_journal.subject(stretch.subject);
    m_sending = true;
    Asked question;
    question.what = Asked::What::Send;
    question.account = m_account;
    question.stretch = stretch;
    question.project = subject != nullptr ? subject->project : 0;
    ask(std::move(question));
}

void Study::ask(Asked asked)
{
    if (!m_togglThread.joinable())
    {
        m_togglThread = std::jthread([this](const std::stop_token& stop) { togglLoop(stop); });
    }
    {
        const std::scoped_lock lock(m_togglMutex);
        m_asked = std::move(asked);
    }
    m_togglWake.notify_all();
}

void Study::togglLoop(const std::stop_token& stop)
{
    namespace toggl = study::toggl;
    while (!stop.stop_requested())
    {
        Asked asked;
        {
            std::unique_lock lock(m_togglMutex);
            if (!m_togglWake.wait(lock, stop, [this] { return m_asked.has_value(); }))
            {
                return;
            }
            asked = std::move(*m_asked);
            m_asked.reset();
        }
        const auto step = toggl::stepFor(asked.stretch);
        toggl::Answer answer = toggl::Answer::BadKey;
        std::string body;
        bool sent = false;
        std::string key = asked.what == Asked::What::Connect
                              ? asked.key
                              : platform::readSecret(kVaultKey).value_or(std::string());
        if (!key.empty())
        {
            toggl::Request request;
            if (asked.what != Asked::What::Send || !asked.account)
            {
                request = toggl::who();
            }
            else
            {
                switch (step)
                {
                case toggl::Step::Start:
                    request = toggl::start(*asked.account, asked.stretch, asked.project);
                    break;
                case toggl::Step::Stop:
                    request = toggl::stop(*asked.account, asked.stretch);
                    break;
                case toggl::Step::Whole:
                    request = toggl::whole(*asked.account, asked.stretch, asked.project);
                    break;
                case toggl::Step::Look:
                    request = toggl::look(asked.stretch);
                    break;
                }
            }
            platform::WebCall call{request.method, std::string(toggl::kHost), request.path, {}, request.body};
            std::string who = toggl::authorization(key);
            call.headers = {"Authorization: " + who, "Content-Type: application/json"};
            auto reply = platform::askWeb(call, kMostAnswer);
            platform::wipe(who);
            platform::wipe(call.headers.front());
            answer = toggl::read(reply.status);
            body = std::move(reply.body);
            sent = reply.sent;
            if (asked.what == Asked::What::Connect && answer == toggl::Answer::Good && toggl::accountFrom(body))
            {
                if (auto kept = platform::keepSecret(kVaultKey, key); !kept)
                {
                    log::warn("study: {}", kept.error().toString());
                    answer = toggl::Answer::Trouble;
                }
            }
        }
        platform::wipe(key);
        platform::wipe(asked.key);
        m_window->post([this, asked = std::move(asked), answer, body = std::move(body), step, sent] {
            answered(asked, answer, body, step, sent);
        });
    }
}

void Study::answered(const Asked& asked, study::toggl::Answer answer, const std::string& body,
                     study::toggl::Step step, bool sent)
{
    namespace toggl = study::toggl;
    const bool good = answer == toggl::Answer::Good;
    m_trouble = good                                  ? ""
                : answer == toggl::Answer::BadKey     ? "key"
                : answer == toggl::Answer::Full       ? "full"
                : answer == toggl::Answer::Trouble    ? "away"
                                                      : "";
    if (asked.what != Asked::What::Send)
    {
        m_connecting = false;
        if (good)
        {
            if (auto account = toggl::accountFrom(body))
            {
                // Another account: what waited was the other one's.
                if (m_account && m_account->workspace != account->workspace)
                {
                    m_journal.forgetToggl();
                }
                m_account = std::move(account);
                m_failures = 0;
                log::info("study: connected to Toggl");
            }
            else
            {
                m_trouble = "away";
            }
        }
        keep();
        send();
        m_listener.changed();
        return;
    }
    m_sending = false;
    // The stretch may have ended, or gone, while this was asked: it is found again by when it began.
    const auto& all = m_journal.stretches();
    const auto now = std::ranges::find_if(all, [&](const study::Stretch& one) {
        return one.start == asked.stretch.start && one.subject == asked.stretch.subject;
    });
    if (now != all.end() && m_account)
    {
        const auto entry = step == toggl::Step::Look ? toggl::sameIn(body, asked.stretch) : toggl::entryFrom(body);
        const auto next = toggl::after(*now, step, answer, good ? entry : std::nullopt, sent);
        m_journal.change(static_cast<std::size_t>(now - all.begin()), next.sent, next.entry);
        keep();
    }
    m_failures = good ? 0 : m_failures + 1;
    if (good || answer == toggl::Answer::Gone || answer == toggl::Answer::Refused)
    {
        if (!good)
        {
            log::warn("study: Toggl did not take a stretch");
        }
        m_failures = 0;
        m_window->setTimer(kStudySend, 1'200ms); // theirs is no more than one a second
    }
    else if (answer != toggl::Answer::BadKey)
    {
        m_window->setTimer(kStudySend, std::chrono::seconds(toggl::wait(answer, m_failures)));
    }
    m_listener.changed();
}

// ---- Discord

void Study::discordLoop(const std::stop_token& stop)
{
    namespace discord = study::discord;
    std::optional<platform::RawPipe> pipe;
    std::string connected; // as which application
    std::string came;
    std::optional<std::optional<discord::Activity>> shown; // what it was told last
    discord::Pace pace;
    std::uint64_t number = 0;
    const auto leave = [&] {
        pipe.reset();
        connected.clear();
        came.clear();
        shown.reset();
        const std::scoped_lock lock(m_discordMutex);
        m_showing = false;
    };
    // Everything that came so far: pings answered, and whether it goes on.
    const auto listen = [&](std::chrono::milliseconds time, bool& ready) {
        auto bytes = pipe->read(time, m_discordWake);
        if (!bytes)
        {
            return false;
        }
        came += *bytes;
        while (true)
        {
            auto packet = discord::unpack(came);
            if (!packet)
            {
                return false;
            }
            if (!*packet)
            {
                return true;
            }
            if ((*packet)->opcode == discord::Opcode::Close)
            {
                return false;
            }
            if ((*packet)->opcode == discord::Opcode::Ping &&
                !pipe->write(discord::packed(discord::Opcode::Pong, (*packet)->body), kPipeTime))
            {
                return false;
            }
            ready = ready || (*packet)->opcode == discord::Opcode::Frame;
        }
    };
    while (!stop.stop_requested())
    {
        std::optional<discord::Activity> wanted;
        std::string app;
        {
            const std::scoped_lock lock(m_discordMutex);
            wanted = m_activity;
            app = m_shownApp;
        }
        if (pipe && connected != app)
        {
            leave();
        }
        if (!pipe)
        {
            if (!wanted)
            {
                WaitForSingleObject(m_discordWake, INFINITE);
                continue;
            }
            for (int i = 0; i < kDiscordPipes && !pipe; ++i)
            {
                pipe = platform::RawPipe::open(std::format(LR"(\\.\pipe\discord-ipc-{})", i));
            }
            bool ready = false;
            if (pipe && pipe->write(discord::hello(app), kPipeTime))
            {
                for (int tries = 0; tries < 20 && !ready && !stop.stop_requested(); ++tries)
                {
                    if (!listen(250ms, ready))
                    {
                        break;
                    }
                }
            }
            if (!ready)
            {
                leave();
                WaitForSingleObject(m_discordWake, kLookForDiscord); // it may be opened later
                continue;
            }
            connected = app;
        }
        if (!shown || *shown != wanted)
        {
            const Seconds now = clockNow();
            if (const Seconds at = pace.at(now); at > now)
            {
                // (What changes meanwhile counts: it is read again.)
                WaitForSingleObject(m_discordWake, static_cast<DWORD>(std::min<Seconds>(at - now, 20) * 1'000));
                continue;
            }
            if (!pipe->write(discord::show(wanted, GetCurrentProcessId(), ++number), kPipeTime))
            {
                leave();
                continue;
            }
            pace.sent(now);
            shown = wanted;
            {
                const std::scoped_lock lock(m_discordMutex);
                m_showing = wanted.has_value();
            }
            if (!wanted)
            {
                // Nothing to show: nothing is kept open for it.
                bool ignored = false;
                static_cast<void>(listen(500ms, ignored));
                leave();
                continue;
            }
        }
        bool ignored = false;
        if (!listen(std::chrono::milliseconds(kListenToDiscord), ignored))
        {
            leave();
        }
    }
    // (As the pipe closes, Discord takes the line away by itself.)
}

} // namespace rmw::core
