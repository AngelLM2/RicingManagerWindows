// The study page (ui/pages/study.slint): the timer, the subjects, Toggl Track and what Discord shows. The core
// keeps all of it (apps/core/src/Study.cpp): asked while the page is there, and told each change.

#include "SettingsApp.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/json/Json.hpp"
#include "rmw/study/Discord.hpp"
#include "rmw/study/Journal.hpp"

#include <windows.h>

#include <shellapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <utility>

namespace rmw::settingsapp
{
namespace
{

using namespace std::chrono_literals;
using ipc::Json;
namespace discord = study::discord;

constexpr std::array<std::string_view, 3> kMoments = {"focus", "rest", "other"};
constexpr std::array<std::string_view, 4> kKinds = {"playing", "listening", "watching", "competing"};
constexpr auto kAskEvery = 3s;

slint::SharedString shared(std::string_view value)
{
    return {value};
}

std::string plain(const slint::SharedString& value)
{
    return std::string(std::string_view(value));
}

slint::Color colorFrom(std::string_view hex, const slint::Color& otherwise)
{
    const auto color = domain::Color::parse(hex);
    return color ? slint::Color::from_rgb_uint8(color->r, color->g, color->b) : otherwise;
}

std::int64_t clockNow() noexcept
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string lengthText(std::int64_t seconds)
{
    const std::int64_t minutes = seconds / 60;
    return minutes >= 60 ? std::format("{}h{:02}", minutes / 60, minutes % 60) : std::format("{} min", minutes);
}

void openSite(const wchar_t* address)
{
    ShellExecuteW(nullptr, L"open", address, nullptr, nullptr, SW_SHOWNORMAL);
}

} // namespace

void SettingsApp::askStudy()
{
    if (m_studyPending)
    {
        return;
    }
    m_studyPending = true;
    call("study.get", Json::object(), [this](Reply reply) {
        m_studyPending = false;
        if (reply)
        {
            showStudy(std::move(*reply));
        }
    });
}

void SettingsApp::doStudy(Json what)
{
    call("study.do", std::move(what), [this](Reply reply) {
        if (!reply)
        {
            failed(reply.error());
            askStudy();
            return;
        }
        showStudy(std::move(*reply));
    });
}

// The page is shown: what it says is kept current while it is, and not a moment longer.
void SettingsApp::followStudy(bool shown)
{
    if (!shown)
    {
        m_studyAsk.stop();
        m_studyTick.stop();
        return;
    }
    askStudy();
    m_studyAsk.start(slint::TimerMode::Repeated, kAskEvery, [this] { askStudy(); });
    m_studyTick.start(slint::TimerMode::Repeated, 1s, [this] { tickStudy(); });
}

void SettingsApp::tickStudy()
{
    const auto& api = m_ui->global<Api>();
    const Json timer = json::memberOr(m_study, "timer", Json::object());
    const std::int64_t ends = json::intOr(timer, "ends", 0);
    const std::int64_t whole = std::max<std::int64_t>(1, json::intOr(timer, "whole", 1'500));
    const std::int64_t left =
        ends > 0 ? std::clamp<std::int64_t>(ends - clockNow(), 0, whole) : json::intOr(timer, "left", whole);
    api.set_study_left(shared(std::format("{}:{:02}", left / 60, left % 60)));
    api.set_study_part(static_cast<float>(left) / static_cast<float>(whole));
}

void SettingsApp::showStudy(Json study)
{
    if (study == m_study)
    {
        tickStudy();
        return;
    }
    m_study = std::move(study);
    const auto& api = m_ui->global<Api>();
    const bool pt = api.get_portuguese();
    const Json timer = json::memberOr(m_study, "timer", Json::object());
    const std::string phase = json::stringOr(timer, "phase", "idle");
    const bool runs = json::intOr(timer, "ends", 0) > 0;
    const bool waits = json::boolOr(timer, "waits", false);
    const bool rest = phase == "rest" || phase == "long-rest";
    api.set_study_runs(runs);
    api.set_study_phase(shared(phase == "idle" || (waits && !rest) ? "idle"
                               : waits                             ? "next-rest"
                               : !runs                             ? "held"
                               : rest                              ? "rest"
                                                                   : "focus"));
    // The subjects, and the one that is on.
    const std::string on = json::stringOr(timer, "subject", "");
    const Json toggl = json::memberOr(m_study, "toggl", Json::object());
    const Json projects = json::memberOr(toggl, "projects", Json::array());
    std::vector<slint::SharedString> names = {shared(pt ? "Sem projeto" : "No project")};
    for (const Json& one : projects)
    {
        names.push_back(shared(json::stringOr(one, "name", "")));
    }
    api.set_toggl_projects(std::make_shared<slint::VectorModel<slint::SharedString>>(std::move(names)));
    std::vector<StudySubjectRow> rows;
    std::vector<slint::SharedString> choices = {shared(pt ? "Sem mat\u00E9ria" : "No subject")};
    int chosen = 0;
    slint::Color tone = m_ui->global<Theme>().get_accent();
    for (const Json& one : json::memberOr(m_study, "subjects", Json::array()))
    {
        StudySubjectRow row;
        const std::string id = json::stringOr(one, "id", "");
        row.id = shared(id);
        row.name = shared(json::stringOr(one, "name", ""));
        row.color = colorFrom(json::stringOr(one, "color", ""), tone);
        const std::int64_t project = json::intOr(one, "project", 0);
        for (std::size_t i = 0; i < projects.size(); ++i)
        {
            if (project != 0 && json::intOr(projects[i], "id", 0) == project)
            {
                row.project = static_cast<int>(i) + 1;
            }
        }
        choices.push_back(row.name);
        if (id == on)
        {
            chosen = static_cast<int>(choices.size()) - 1;
            tone = row.color;
        }
        rows.push_back(std::move(row));
    }
    api.set_study_subjects(std::make_shared<slint::VectorModel<StudySubjectRow>>(std::move(rows)));
    api.set_study_choices(std::make_shared<slint::VectorModel<slint::SharedString>>(std::move(choices)));
    api.set_study_chosen(chosen);
    api.set_study_tone(tone);
    // The days, today the last one.
    const std::int64_t today = json::intOr(m_study, "today", 0);
    api.set_study_today(shared(lengthText(today)));
    api.set_study_streak(static_cast<int>(json::intOr(m_study, "streak", 0)));
    const Json week = json::memberOr(m_study, "week", Json::array());
    constexpr std::int64_t kOneFocus = 25LL * 60; // a minute is not a full day's bar
    std::int64_t most = std::max<std::int64_t>(kOneFocus, json::intOr(m_study, "goal", 0) * 60);
    for (const Json& day : week)
    {
        most = std::max(most, day.is_number_integer() ? day.get<std::int64_t>() : 0);
    }
    SYSTEMTIME local{};
    GetLocalTime(&local);
    constexpr std::array<std::string_view, 7> kPt = {"D", "S", "T", "Q", "Q", "S", "S"};
    constexpr std::array<std::string_view, 7> kEn = {"S", "M", "T", "W", "T", "F", "S"};
    std::vector<StudyDay> days;
    for (std::size_t i = 0; i < week.size() && i < 7; ++i)
    {
        StudyDay day;
        day.name = shared((pt ? kPt : kEn)[(local.wDayOfWeek + 1U + i) % 7U]);
        day.part = static_cast<float>(week[i].is_number_integer() ? week[i].get<std::int64_t>() : 0) /
                   static_cast<float>(most);
        days.push_back(std::move(day));
    }
    api.set_study_week(std::make_shared<slint::VectorModel<StudyDay>>(std::move(days)));
    // The times.
    const Json lengths = json::memberOr(m_study, "lengths", Json::object());
    api.set_study_focus(static_cast<float>(json::intOr(lengths, "focus", 25)));
    api.set_study_rest(static_cast<float>(json::intOr(lengths, "rest", 5)));
    api.set_study_long_rest(static_cast<float>(json::intOr(lengths, "longRest", 15)));
    api.set_study_goal(static_cast<float>(json::intOr(m_study, "goal", 0)));
    api.set_study_rests(json::boolOr(lengths, "restsByItself", true));
    api.set_study_focuses(json::boolOr(lengths, "focusesByItself", false));
    api.set_study_sound(json::boolOr(m_study, "sound", true));
    // Toggl.
    api.set_toggl_state(shared(json::boolOr(toggl, "busy", false)        ? "busy"
                               : json::boolOr(toggl, "connected", false) ? "on"
                                                                         : "off"));
    api.set_toggl_name(shared(json::stringOr(toggl, "name", "")));
    api.set_toggl_trouble(shared(json::stringOr(toggl, "trouble", "")));
    // Discord: as it is written, and as it will be read.
    const Json kept = json::memberOr(m_study, "discord", Json::object());
    const discord::Settings settings = discord::settingsFrom(kept, discord::defaults(pt));
    api.set_discord_on(settings.on);
    api.set_discord_showing(json::boolOr(kept, "showing", false));
    api.set_discord_app(shared(json::stringOr(kept, "app", "")));
    api.set_discord_needs_app(json::boolOr(kept, "needsApp", false));
    api.set_discord_help(shared(pt ? "Escreva {mat\u00E9ria} no lugar do que voc\u00EA estuda e {hoje} no lugar de quanto j\u00E1 estudou hoje."
                                   : "Write {subject} for what you are studying and {today} for how much you did today."));
    constexpr std::string_view kApp = "Ricing Manager";
    constexpr std::array<std::string_view, 4> kSaysPt = {"Jogando", "Ouvindo", "Assistindo", "Competindo em"};
    constexpr std::array<std::string_view, 4> kSaysEn = {"Playing", "Listening to", "Watching", "Competing in"};
    discord::Moment moment;
    moment.runs = true;
    moment.today = today;
    moment.portuguese = pt;
    moment.subject = chosen > 0 ? plain(*api.get_study_choices()->row_data(static_cast<std::size_t>(chosen)))
                                : std::string(pt ? "Matem\u00E1tica" : "Mathematics");
    std::vector<DiscordCard> cards;
    for (const auto& card : {settings.focus, settings.rest, settings.other})
    {
        const auto kind = std::ranges::find(kKinds, discord::toString(card.kind)) - kKinds.begin();
        DiscordCard shown;
        shown.shown = card.shown;
        shown.kind = static_cast<int>(kind);
        const std::string name = discord::filled(card.name, moment);
        shown.name = shared(card.name);
        shown.days = card.days;
        shown.first = shared(card.first);
        shown.second = shared(card.second);
        shown.clock = card.clock;
        shown.says = shared(std::format("{} {}", (pt ? kSaysPt : kSaysEn)[static_cast<std::size_t>(kind)],
                                         name.empty() ? kApp : std::string_view(name)));
        std::string first = discord::filled(card.first, moment);
        std::string second = discord::filled(card.second, moment);
        if (first.empty())
        {
            std::swap(first, second); // as it is sent
        }
        shown.seen_first = shared(first);
        shown.seen_second = shared(second);
        cards.push_back(std::move(shown));
    }
    api.set_discord_cards(std::make_shared<slint::VectorModel<DiscordCard>>(std::move(cards)));
    tickStudy();
}

void SettingsApp::bindStudy()
{
    const auto& api = m_ui->global<Api>();
    api.on_study_do([this](const slint::SharedString& what) { doStudy({{"what", plain(what)}}); });
    api.on_study_choose([this](int index) {
        const Json subjects = json::memberOr(m_study, "subjects", Json::array());
        const bool none = index <= 0 || static_cast<std::size_t>(index) > subjects.size();
        doStudy({{"what", "choose"},
                 {"subject", none ? std::string()
                                  : json::stringOr(subjects[static_cast<std::size_t>(index) - 1], "id", "")}});
    });
    api.on_study_add([this](const slint::SharedString& name) { doStudy({{"what", "add"}, {"name", plain(name)}}); });
    api.on_study_rename([this](const slint::SharedString& id, const slint::SharedString& name) {
        doStudy({{"what", "rename"}, {"subject", plain(id)}, {"name", plain(name)}});
    });
    api.on_study_paint([this](const slint::SharedString& id) {
        // The next of our colors after the one it has.
        std::string now;
        for (const Json& one : json::memberOr(m_study, "subjects", Json::array()))
        {
            now = json::stringOr(one, "id", "") == plain(id) ? json::stringOr(one, "color", "") : now;
        }
        constexpr std::size_t kColors = 8;
        std::size_t next = 0;
        for (std::size_t i = 0; i < kColors; ++i)
        {
            next = study::colorOfSubject(i).toHex() == now ? i + 1 : next;
        }
        doStudy({{"what", "paint"}, {"subject", plain(id)}, {"color", study::colorOfSubject(next).toHex()}});
    });
    api.on_study_link([this](const slint::SharedString& id, int index) {
        const Json projects = json::memberOr(json::memberOr(m_study, "toggl", Json::object()), "projects", Json::array());
        const bool none = index <= 0 || static_cast<std::size_t>(index) > projects.size();
        doStudy({{"what", "link"},
                 {"subject", plain(id)},
                 {"project", none ? 0 : json::intOr(projects[static_cast<std::size_t>(index) - 1], "id", 0)}});
    });
    api.on_study_remove([this](const slint::SharedString& id) { doStudy({{"what", "remove"}, {"subject", plain(id)}}); });
    api.on_study_length([this](const slint::SharedString& which, float value) {
        const auto minutes = static_cast<std::int64_t>(std::lround(value));
        doStudy(plain(which) == "goal" ? Json{{"what", "goal"}, {"minutes", minutes}}
                                       : Json{{"what", "lengths"}, {plain(which), minutes}});
    });
    api.on_study_flag([this](const slint::SharedString& which, bool on) {
        doStudy(plain(which) == "sound" ? Json{{"what", "sound"}, {"on", on}}
                                        : Json{{"what", "lengths"}, {plain(which), on}});
    });
    api.on_toggl_connect([this](const slint::SharedString& key) {
        doStudy({{"what", "connect"}, {"key", plain(key)}});
        m_ui->global<Api>().set_toggl_state("busy");
    });
    api.on_toggl_profile([] { openSite(L"https://track.toggl.com/profile"); });
    api.on_toggl_refresh([this] { doStudy({{"what", "projects"}}); });
    api.on_toggl_disconnect([this] { doStudy({{"what", "disconnect"}}); });
    const auto change = [this](const std::function<void(discord::Settings&)>& how) {
        const bool pt = m_ui->global<Api>().get_portuguese();
        auto settings = discord::settingsFrom(json::memberOr(m_study, "discord", Json::object()), discord::defaults(pt));
        how(settings);
        Json asked = discord::toJson(settings);
        asked["what"] = "discord";
        doStudy(std::move(asked));
    };
    const auto cardOf = [](discord::Settings& settings, int moment) -> discord::Card& {
        return moment == 1 ? settings.rest : moment == 2 ? settings.other : settings.focus;
    };
    api.on_discord_switch([change](bool on) { change([on](discord::Settings& settings) { settings.on = on; }); });
    api.on_discord_card_flag([change, cardOf](int moment, const slint::SharedString& which, bool on) {
        change([&](discord::Settings& settings) {
            (plain(which) == "clock" ? cardOf(settings, moment).clock : cardOf(settings, moment).shown) = on;
        });
    });
    api.on_discord_card_kind([change, cardOf](int moment, int kind) {
        const auto which = discord::kindFrom(kKinds[static_cast<std::size_t>(std::clamp(kind, 0, 3))]);
        change([&](discord::Settings& settings) { cardOf(settings, moment).kind = which.value_or(discord::Kind::Playing); });
    });
    api.on_discord_card_words(
        [change, cardOf](int moment, const slint::SharedString& which, const slint::SharedString& words) {
            change([&](discord::Settings& settings) {
                discord::Card& card = cardOf(settings, moment);
                const std::string what = plain(which);
                (what == "name" ? card.name : what == "first" ? card.first : card.second) = plain(words);
            });
        });
    api.on_discord_card_days([change, cardOf](int moment, int days) {
        change([&](discord::Settings& settings) { cardOf(settings, moment).days = std::clamp(days, 0, discord::kMostDays); });
    });
    api.on_discord_app_edited([this](const slint::SharedString& app) { doStudy({{"what", "app"}, {"app", plain(app)}}); });
    api.on_discord_portal([] { openSite(L"https://discord.com/developers/applications"); });
}

} // namespace rmw::settingsapp
