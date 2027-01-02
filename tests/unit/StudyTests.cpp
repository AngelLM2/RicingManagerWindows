#include "rmw/study/Discord.hpp"
#include "rmw/study/Journal.hpp"
#include "rmw/study/Timer.hpp"
#include "rmw/study/Toggl.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

// The study timer: focus and rest, the subjects and what was studied, what Toggl is asked, what Discord shows.
namespace
{

using namespace rmw::study;
namespace json = rmw::json;

constexpr Seconds kStart = 1'798'800'000; // a day of January 2027
constexpr Seconds kMinute = 60;

std::vector<Event::Kind> kindsOf(const Events& events)
{
    std::vector<Event::Kind> kinds;
    for (const Event& event : events)
    {
        kinds.push_back(event.kind);
    }
    return kinds;
}

TEST(Study, FocusRestAndFocusAgain)
{
    using enum Event::Kind;
    Timer timer;
    timer.set({.focus = 25, .rest = 5, .longRest = 15, .rounds = 2});
    EXPECT_EQ(kindsOf(timer.focus("s1", kStart)), std::vector{FocusBegan});
    EXPECT_EQ(timer.left(kStart + kMinute), 24 * kMinute);
    EXPECT_TRUE(timer.tick(kStart + (24 * kMinute)).empty());
    const Events done = timer.tick(kStart + (25 * kMinute) + 1);
    EXPECT_EQ(kindsOf(done), (std::vector{FocusEnded, RoundDone, RestBegan}));
    EXPECT_EQ(done.front().end - done.front().start, 25 * kMinute) << "to its end, not to when it was noticed";
    EXPECT_EQ(timer.phase(), Phase::Rest);
    EXPECT_EQ(kindsOf(timer.tick(kStart + (30 * kMinute))), std::vector{RestOver});
    EXPECT_TRUE(timer.waits()) << "the next focus is the person's to begin";
    EXPECT_FALSE(timer.due().has_value()) << "and nothing wakes up meanwhile";
    EXPECT_EQ(kindsOf(timer.resume(kStart + (40 * kMinute))), std::vector{FocusBegan});
    EXPECT_EQ(kindsOf(timer.tick(kStart + (65 * kMinute))), (std::vector{FocusEnded, RoundDone, RestBegan}));
    EXPECT_EQ(timer.phase(), Phase::LongRest);
    EXPECT_EQ(kindsOf(timer.stop(kStart + (66 * kMinute))), std::vector{Stopped});
    EXPECT_EQ(timer.phase(), Phase::Idle);
    EXPECT_EQ(timer.round(), 0);
}

TEST(Study, APauseIsNotStudied)
{
    using enum Event::Kind;
    Timer timer;
    static_cast<void>(timer.focus("s1", kStart));
    const Events paused = timer.pause(kStart + (10 * kMinute));
    ASSERT_EQ(kindsOf(paused), std::vector{FocusEnded});
    EXPECT_EQ(paused[0].end - paused[0].start, 10 * kMinute);
    EXPECT_EQ(timer.left(kStart + (90 * kMinute)), 15 * kMinute) << "held, it stays";
    EXPECT_TRUE(timer.pause(kStart + (20 * kMinute)).empty());
    EXPECT_EQ(kindsOf(timer.resume(kStart + (60 * kMinute))), std::vector{FocusBegan});
    EXPECT_EQ(timer.due(), kStart + (75 * kMinute));
    // Another subject in the middle of it: two stretches, one focus.
    const Events other = timer.focus("s2", kStart + (65 * kMinute));
    ASSERT_EQ(kindsOf(other), (std::vector{FocusEnded, FocusBegan}));
    EXPECT_EQ(other[0].subject, "s1");
    EXPECT_EQ(other[1].subject, "s2");
    EXPECT_EQ(timer.due(), kStart + (75 * kMinute));
}

TEST(Study, ThePcThatSleptOrWasOffDidNotStudy)
{
    using enum Event::Kind;
    Timer timer;
    timer.set({.focusesByItself = true});
    static_cast<void>(timer.focus("s1", kStart));
    // Eight hours later: one focus, one rest, and the next one waits for somebody.
    const Events late = timer.tick(kStart + (8 * 60 * kMinute));
    EXPECT_EQ(kindsOf(late), (std::vector{FocusEnded, RoundDone, RestBegan, RestOver}));
    EXPECT_TRUE(timer.waits());

    Timer before;
    static_cast<void>(before.focus("s1", kStart));
    const json::Json kept = before.toJson();
    Timer after;
    EXPECT_TRUE(after.restore(kept, kStart + (5 * kMinute), kStart + (5 * kMinute) + 20).empty())
        << "the program started again: it goes on";
    EXPECT_EQ(after.due(), before.due());
    Timer off;
    const Events held = off.restore(kept, kStart + (5 * kMinute), kStart + (300 * kMinute));
    ASSERT_EQ(kindsOf(held), std::vector{FocusEnded});
    EXPECT_EQ(held[0].end, kStart + (5 * kMinute)) << "to the last moment it is known to have run";
    EXPECT_TRUE(off.held());
    EXPECT_EQ(off.left(kStart + (400 * kMinute)), 20 * kMinute);
    Timer broken;
    EXPECT_TRUE(broken.restore(json::Json::parse(R"({"phase":"focus","ends":99999999999,"since":1})"), kStart, kStart).empty());
    EXPECT_EQ(broken.phase(), Phase::Idle);
    EXPECT_TRUE(broken.restore(json::Json(7), kStart, kStart).empty());
}

TEST(Study, SubjectsHaveOneNameEach)
{
    Journal journal;
    const std::string math = journal.add("  Matem\xC3\xA1tica \n ");
    EXPECT_EQ(journal.subject(math)->name, "Matem\xC3\xA1tica");
    EXPECT_EQ(journal.add("Matem\xC3\xA1tica"), math);
    EXPECT_TRUE(journal.add(" \t ").empty());
    const std::string physics = journal.add("Physics");
    EXPECT_NE(journal.subject(math)->color, journal.subject(physics)->color);
    EXPECT_FALSE(journal.rename(physics, "Matem\xC3\xA1tica"));
    EXPECT_TRUE(journal.rename(physics, "F\xC3\xADsica"));
    EXPECT_TRUE(journal.remove(physics));
    EXPECT_NE(journal.add("History"), physics) << "a number is of one subject, for good";
    EXPECT_EQ(cleanName(std::string(80, 'a')).size(), 60U);
    for (int i = 0; i < 100; ++i)
    {
        journal.add("x" + std::to_string(i));
    }
    EXPECT_EQ(journal.subjects().size(), 40U);
}

TEST(Study, CountsTheDaysInARow)
{
    Journal journal;
    const std::string id = journal.add("History");
    constexpr Seconds kDay = 86'400;
    constexpr Seconds kHere = -3 * 3'600; // three hours behind UTC
    const Seconds noon = 1'798'804'800;
    for (const int day : {4, 2, 1, 0})
    {
        const Seconds at = noon - (day * kDay);
        journal.began({Event::Kind::FocusBegan, at, at, id}, false);
        journal.ended({Event::Kind::FocusEnded, at, at + (30 * kMinute), id});
    }
    const Summary summary = journal.summary(noon + 3'600, kHere);
    EXPECT_EQ(summary.today, 30 * kMinute);
    EXPECT_EQ(summary.streak, 3);
    EXPECT_EQ(summary.week[6 - 4], 30 * kMinute);
    EXPECT_EQ(summary.week[6 - 3], 0);
    ASSERT_EQ(summary.shares.size(), 1U);
    EXPECT_EQ(summary.shares[0].seconds, 120 * kMinute);
    EXPECT_EQ(journal.summary(noon + kDay, kHere).streak, 3) << "today may still come";
    EXPECT_EQ(journal.summary(noon + (2 * kDay), kHere).streak, 0);
    // A wrong click is not a stretch.
    journal.began({Event::Kind::FocusBegan, noon + 9'000, 0, id}, false);
    journal.ended({Event::Kind::FocusEnded, noon + 9'000, noon + 9'005, id});
    EXPECT_EQ(journal.stretches().size(), 4U);
    // Kept and read again, the same.
    const Journal again = Journal::fromJson(journal.toJson());
    EXPECT_EQ(again.stretches(), journal.stretches());
    EXPECT_EQ(again.subjects(), journal.subjects());
    EXPECT_TRUE(Journal::fromJson(json::Json::parse(R"({"subjects":[7,{"id":""}],"stretches":[{"start":-1},null,{"start":5,"end":2}]})"))
                    .stretches()
                    .empty());
}

const toggl::Account kAccount{.name = "Ana", .workspace = 77, .projects = {{5, 77, "School"}, {6, 99, "Work"}}};

// What the creatures grow with: all of it, also of the stretches that are no longer kept one by one.
TEST(Study, AllThatWasStudiedIsNeverForgotten)
{
    Journal journal;
    const std::string id = journal.add("Math");
    constexpr Seconds kFirst = 1'700'000'000;
    constexpr int kTimes = 30'000;
    constexpr Seconds kLong = 600;
    for (int i = 0; i < kTimes; ++i)
    {
        const Seconds at = kFirst + (static_cast<Seconds>(i) * 1'000);
        journal.began({Event::Kind::FocusBegan, at, 0, id}, false);
        journal.ended({Event::Kind::FocusEnded, at, at + kLong, id});
    }
    const Seconds now = kFirst + (static_cast<Seconds>(kTimes) * 1'000);
    EXPECT_LT(journal.stretches().size(), static_cast<std::size_t>(kTimes));
    EXPECT_EQ(journal.summary(now, 0).all, kLong * kTimes);
    EXPECT_EQ(Journal::fromJson(journal.toJson()).summary(now, 0).all, kLong * kTimes) << "after a restart too";
}

TEST(StudyToggl, AsksForTwoThingsAStretch)
{
    Stretch stretch{.start = kStart, .subject = "s1", .name = "History", .sent = Sent::Waits};
    EXPECT_EQ(toggl::stepFor(stretch), toggl::Step::Start);
    const auto start = toggl::start(kAccount, stretch, 5);
    EXPECT_EQ(start.method, "POST");
    EXPECT_EQ(start.path, "/api/v9/workspaces/77/time_entries");
    const auto body = json::Json::parse(start.body);
    EXPECT_EQ(body["duration"], -1);
    EXPECT_EQ(body["project_id"], 5);
    EXPECT_EQ(body["created_with"], "Mira");
    EXPECT_FALSE(json::Json::parse(toggl::start(kAccount, stretch, 6).body).contains("project_id"))
        << "a project of another workspace would have it refused";
    auto next = toggl::after(stretch, toggl::Step::Start, toggl::Answer::Good, 1'234, true);
    EXPECT_EQ(next.sent, Sent::Running);
    stretch.sent = next.sent;
    stretch.entry = next.entry;
    stretch.end = kStart + (25 * kMinute);
    stretch.sent = Sent::Ends;
    const auto stop = toggl::stop(kAccount, stretch);
    EXPECT_EQ(stop.method, "PUT");
    EXPECT_EQ(stop.path, "/api/v9/workspaces/77/time_entries/1234");
    EXPECT_EQ(json::Json::parse(stop.body)["duration"], 1'500);
    EXPECT_EQ(toggl::after(stretch, toggl::Step::Stop, toggl::Answer::Good, std::nullopt, true).sent, Sent::Done);
    EXPECT_EQ(toggl::after(stretch, toggl::Step::Stop, toggl::Answer::Gone, std::nullopt, true).sent, Sent::Done)
        << "taken away there: theirs to take";
}

TEST(StudyToggl, WithoutTheInternetItIsSentLaterAndOnce)
{
    using enum toggl::Answer;
    Stretch stretch{.start = kStart, .end = kStart + 600, .subject = "s1", .name = "History", .sent = Sent::Waits};
    EXPECT_EQ(toggl::stepFor(stretch), toggl::Step::Whole);
    EXPECT_EQ(toggl::after(stretch, toggl::Step::Whole, Trouble, std::nullopt, false).sent, Sent::Waits);
    EXPECT_EQ(toggl::after(stretch, toggl::Step::Whole, Full, std::nullopt, true).sent, Sent::Waits);
    EXPECT_EQ(toggl::after(stretch, toggl::Step::Whole, BadKey, std::nullopt, true).sent, Sent::Waits)
        << "kept until the key is right again";
    // It may have got there: looked for, before it is sent again.
    stretch.sent = toggl::after(stretch, toggl::Step::Whole, Trouble, std::nullopt, true).sent;
    EXPECT_EQ(stretch.sent, Sent::Unsure);
    EXPECT_EQ(toggl::stepFor(stretch), toggl::Step::Look);
    const std::string there = R"([{"id":9,"start":"2026-12-31T00:00:00Z","description":"History"},
        {"id":10,"start":")" + toggl::stamp(kStart) + R"(","description":"History"}])";
    EXPECT_EQ(toggl::sameIn(there, stretch), 10);
    EXPECT_EQ(toggl::after(stretch, toggl::Step::Look, Good, 10, true).sent, Sent::Ends);
    EXPECT_EQ(toggl::after(stretch, toggl::Step::Look, Good, std::nullopt, true).sent, Sent::Waits);
    EXPECT_EQ(toggl::read(402), Full);
    EXPECT_EQ(toggl::read(429), Full);
    EXPECT_EQ(toggl::read(403), BadKey);
    EXPECT_EQ(toggl::read(0), Trouble);
    EXPECT_EQ(toggl::read(503), Trouble);
    EXPECT_EQ(toggl::read(400), Refused);
    EXPECT_LT(toggl::wait(Trouble, 1), toggl::wait(Trouble, 4));
    EXPECT_EQ(toggl::wait(Trouble, 90), 3'600);
}

TEST(StudyToggl, ReadsWhatItAnswersWithCare)
{
    const auto account = toggl::accountFrom(
        R"({"fullname":"Ana","default_workspace_id":77,"projects":[{"id":5,"workspace_id":77,"name":"School","active":true},
            {"id":8,"workspace_id":77,"name":"Old","active":false},{"id":"x"},3]})");
    ASSERT_TRUE(account.has_value());
    EXPECT_EQ(account->projects.size(), 1U);
    EXPECT_FALSE(toggl::accountFrom("<html>").has_value());
    EXPECT_FALSE(toggl::accountFrom("{}").has_value());
    EXPECT_FALSE(toggl::entryFrom("[]").has_value());
    EXPECT_EQ(toggl::authorization("abc"), "Basic YWJjOmFwaV90b2tlbg==");
    EXPECT_TRUE(toggl::looksLikeKey("0123456789abcdef0123456789abcdef"));
    EXPECT_FALSE(toggl::looksLikeKey("0123456789abcdef0123456789abcde\n"));
    EXPECT_EQ(toggl::stamp(0), "1970-01-01T00:00:00Z");
    EXPECT_EQ(toggl::unstamp("2027-01-02T03:04:05Z"), toggl::unstamp("2027-01-02T00:04:05.123-03:00"));
    EXPECT_EQ(toggl::unstamp(toggl::stamp(kStart)), kStart);
    for (const char* wrong : {"", "2027-13-02T03:04:05Z", "2027-01-02T03:04:05", "2027-01-02 03:04:05Z", "2027-01-02T03:04:05+"})
    {
        EXPECT_FALSE(toggl::unstamp(wrong).has_value()) << wrong;
    }
}

TEST(StudyDiscord, ShowsTheWordsThePersonChose)
{
    namespace dc = discord;
    dc::Settings settings = dc::defaults(true);
    dc::Moment moment{.phase = Phase::Focus, .runs = true, .subject = "Hist\xC3\xB3ria", .today = 80 * kMinute, .round = 2,
                      .began = kStart, .ends = kStart + 1'500, .portuguese = true};
    EXPECT_FALSE(dc::activityFor(settings, moment).has_value()) << "off until it is asked for";
    settings.on = true;
    auto activity = dc::activityFor(settings, moment);
    ASSERT_TRUE(activity.has_value());
    EXPECT_EQ(activity->first, "Estudando Hist\xC3\xB3ria");
    EXPECT_EQ(activity->second, "1h20 hoje");
    EXPECT_EQ(activity->ends, kStart + 1'500);
    settings.focus = {.kind = dc::Kind::Listening, .first = "{subject} - {round}", .second = "", .clock = false};
    activity = dc::activityFor(settings, moment);
    EXPECT_EQ(activity->first, "Hist\xC3\xB3ria - 2");
    EXPECT_EQ(activity->began, 0);
    moment.subject.clear();
    settings.focus.first = "Estudando: {mat\xC3\xA9ria}";
    EXPECT_EQ(dc::activityFor(settings, moment)->first, "Estudando");
    settings.focus.shown = false;
    EXPECT_FALSE(dc::activityFor(settings, moment).has_value());
    moment.runs = false; // held: neither studying nor resting
    EXPECT_FALSE(dc::activityFor(settings, moment).has_value());
    settings.other = {.shown = true, .kind = dc::Kind::Watching, .first = "x", .second = ""};
    EXPECT_EQ(dc::activityFor(settings, moment)->ends, 0);
    EXPECT_EQ(dc::settingsFrom(dc::toJson(settings), dc::defaults(false)), settings);
    EXPECT_EQ(dc::settingsFrom(json::Json("?"), dc::defaults(false)), dc::defaults(false));
}

// The owner: "or everyone has Mira as their activity, and not, say, Roblox for 999 days".
TEST(StudyDiscord, TheNameAndTheTimeAreThePersonsToo)
{
    namespace dc = discord;
    constexpr Seconds kDay = 86'400;
    dc::Settings settings = dc::defaults(true);
    settings.on = true;
    settings.other = {.shown = true, .name = "Roblox", .first = "h\xC3\xA1 999 dias", .days = 999};
    dc::Moment moment{.began = kStart};
    auto activity = dc::activityFor(settings, moment);
    ASSERT_TRUE(activity.has_value());
    EXPECT_EQ(activity->name, "Roblox");
    EXPECT_EQ(activity->began, kStart - (999 * kDay));
    EXPECT_EQ(activity->ends, 0);
    auto body = json::Json::parse(dc::show(activity, 42, 1).substr(8))["args"]["activity"];
    EXPECT_EQ(body["name"], "Roblox");
    EXPECT_EQ(body["timestamps"]["start"], (kStart - (999 * kDay)) * 1'000);
    // The name alone is enough, and without one it is the application's.
    settings.other.first.clear();
    activity = dc::activityFor(settings, moment);
    ASSERT_TRUE(activity.has_value());
    body = json::Json::parse(dc::show(activity, 42, 2).substr(8))["args"]["activity"];
    EXPECT_FALSE(body.contains("details"));
    settings.other.name.clear();
    EXPECT_FALSE(dc::activityFor(settings, moment).has_value()) << "nothing to say";
    EXPECT_FALSE(json::Json::parse(dc::show(dc::Activity{.first = "xy"}, 42, 3).substr(8))["args"]["activity"].contains("name"));
    // A focus from long ago counts up, and not down to its end.
    settings.focus.days = 3;
    moment = {.phase = Phase::Focus, .runs = true, .subject = "Arte", .began = kStart, .ends = kStart + 1'500};
    activity = dc::activityFor(settings, moment);
    EXPECT_EQ(activity->ends, 0);
    EXPECT_EQ(activity->began, kStart - (3 * kDay));
    // What was kept by 3.4.0 has neither; what is out of bounds is brought back.
    EXPECT_EQ(dc::settingsFrom(json::Json::parse(R"({"on":true,"other":{"shown":true,"first":"a"}})"), dc::defaults(true)).other.days, 0);
    EXPECT_EQ(dc::settingsFrom(json::Json::parse(R"({"other":{"days":123456789}})"), dc::defaults(true)).other.days, dc::kMostDays);
    EXPECT_EQ(dc::settingsFrom(dc::toJson(settings), dc::defaults(false)), settings);
}

TEST(StudyDiscord, SpeaksItsPipe)
{
    namespace dc = discord;
    std::string bytes = dc::hello("123456789012345678");
    EXPECT_EQ(static_cast<unsigned char>(bytes[4]), bytes.size() - 8);
    bytes += dc::packed(dc::Opcode::Ping, "{}") + std::string("\x01\0\0", 3);
    auto first = dc::unpack(bytes);
    ASSERT_TRUE(first.has_value() && first->has_value());
    EXPECT_EQ((*first)->opcode, dc::Opcode::Handshake);
    EXPECT_EQ((*dc::unpack(bytes))->opcode, dc::Opcode::Ping);
    EXPECT_FALSE(dc::unpack(bytes)->has_value()) << "the rest has not come yet";
    std::string strange = "HTTP/1.1 200 OK";
    EXPECT_FALSE(dc::unpack(strange).has_value());
    const std::string shown = dc::show(dc::Activity{.first = "x", .began = 5, .ends = 9}, 42, 1);
    const auto body = json::Json::parse(shown.substr(8));
    EXPECT_EQ(body["cmd"], "SET_ACTIVITY");
    EXPECT_EQ(body["args"]["activity"]["details"], "x ") << "a line of one letter is refused";
    EXPECT_EQ(body["args"]["activity"]["timestamps"]["end"], 9'000);
    EXPECT_TRUE(json::Json::parse(dc::show(std::nullopt, 42, 2).substr(8))["args"]["activity"].is_null());
    EXPECT_TRUE(dc::looksLikeApp("123456789012345678"));
    EXPECT_FALSE(dc::looksLikeApp("12345678901234567a"));
    dc::Pace pace;
    for (int i = 0; i < 4; ++i)
    {
        EXPECT_EQ(pace.at(100 + i), 100 + i);
        pace.sent(100 + i);
    }
    EXPECT_EQ(pace.at(104), 120) << "no more than it takes";
}

} // namespace
