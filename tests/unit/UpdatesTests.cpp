// Updates of the app itself (ADR-0031): what a release says, where it may come from, when it goes on.
#include "rmw/updates/Updates.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>

namespace
{

using namespace std::chrono_literals;
using namespace rmw::updates;
using rmw::domain::SemVer;

const std::string kHash(64, 'a');
constexpr std::int64_t kNow = 1'800'000'000;
constexpr std::int64_t kHour = 3'600;

SemVer version(std::string_view text)
{
    return SemVer::parse(text).value();
}

State waiting(const std::string& text)
{
    State state;
    state.version = text;
    state.sha256 = kHash;
    return state;
}

TEST(UpdateChecksums, TheOneSetupOfTheRelease)
{
    const auto alone = parseChecksums(kHash + "  RicingManager-3.2.0-setup.exe");
    ASSERT_TRUE(alone.has_value());
    EXPECT_EQ(alone->version.toString(), "3.2.0");
    EXPECT_EQ(alone->sha256, kHash);

    // Among the release's other files, with Windows' line ends, a binary mark and capital letters.
    const auto among = parseChecksums(std::string(64, 'b') + "  diva-stage.rice\r\n" + std::string(64, 'C') +
                                      " *RicingManager-10.0.12-setup.exe\r\n" + std::string(64, 'd') +
                                      "  sbom.spdx.json\r\n");
    ASSERT_TRUE(among.has_value());
    EXPECT_EQ(among->version.toString(), "10.0.12");
    EXPECT_EQ(among->sha256, std::string(64, 'c'));
}

TEST(UpdateChecksums, WhatDoesNotReadIsRefused)
{
    const std::string setup = "  RicingManager-3.2.0-setup.exe\n";
    for (const std::string& text :
         {std::string(), std::string("<html>Not Found</html>"), std::string(63, 'a') + setup,
          std::string(64, 'g') + setup, kHash + " RicingManager-3.2.0-setup.exe",
          kHash + "  RicingManager--setup.exe", kHash + "  RicingManager-3.2-setup.exe",
          kHash + "  RicingManager-3.2.0-beta-setup.exe", kHash + "  RicingManager-../../3.2.0-setup.exe",
          kHash + "  RicingManager-03.2.0-setup.exe",
          kHash + setup + kHash + "  RicingManager-3.3.0-setup.exe",
          std::string(70'000, '\n') + kHash + setup})
    {
        EXPECT_FALSE(parseChecksums(text).has_value()) << text.substr(0, 120);
    }
}

TEST(UpdateSource, GitHubAndWhereItKeepsFiles)
{
    const Source source = Source::github();
    EXPECT_FALSE(source.isLocal());
    EXPECT_EQ(source.checksumsUrl(),
              "https://github.com/AngelLM2/RicingManagerWindows/releases/latest/download/SHA256SUMS.txt");
    EXPECT_EQ(source.installerUrl(version("3.2.0")),
              "https://github.com/AngelLM2/RicingManagerWindows/releases/download/v3.2.0/"
              "RicingManager-3.2.0-setup.exe");
    EXPECT_EQ(source.address(source.checksumsUrl()),
              (Address{true, "github.com", 443,
                       "/AngelLM2/RicingManagerWindows/releases/latest/download/SHA256SUMS.txt"}));
    EXPECT_EQ(source.address("https://release-assets.githubusercontent.com/a/b?sp=r&sig=x%2By#top"),
              (Address{true, "release-assets.githubusercontent.com", 443, "/a/b?sp=r&sig=x%2By"}));
    EXPECT_EQ(source.address("https://GitHub.com"), (Address{true, "github.com", 443, "/"}));
}

TEST(UpdateSource, NowhereElse)
{
    const Source source = Source::github();
    for (const char* url :
         {"", "http://github.com/a", "ftp://github.com/a", "https://", "https:///a", "https://example.com/a",
          "https://github.com.example.com/a", "https://notgithub.com/a", "https://.githubusercontent.com/a",
          "https://evilgithubusercontent.com/a", "https://github.com@example.com/a",
          "https://example.com\\@github.com/a", "https://github.com:8443/a", "https://github.com/a b",
          "https://github.com/a\\b", "https://github.com/a\r\nHost: b", "/relative", "//github.com/a",
          "http://127.0.0.1:8080/a"})
    {
        EXPECT_FALSE(source.address(url).has_value()) << url;
    }
    EXPECT_FALSE(source.address("https://github.com/" + std::string(9'000, 'a')).has_value());
}

TEST(UpdateSource, TheTestsOwnServerIsThisComputerOnly)
{
    const auto local = Source::local("http://127.0.0.1:8123/");
    ASSERT_TRUE(local.has_value());
    EXPECT_TRUE(local->isLocal());
    EXPECT_EQ(local->checksumsUrl(), "http://127.0.0.1:8123/SHA256SUMS.txt");
    EXPECT_EQ(local->address(local->installerUrl(version("3.2.0"))),
              (Address{false, "127.0.0.1", 8123, "/RicingManager-3.2.0-setup.exe"}));
    EXPECT_FALSE(local->address("https://github.com/a").has_value());
    EXPECT_FALSE(local->address("http://127.0.0.1:81234/a").has_value());
    for (const char* url :
         {"", "http://127.0.0.1:8123", "http://127.0.0.1/", "http://127.0.0.1:/", "http://127.0.0.1:0/",
          "http://127.0.0.1:99999/", "https://127.0.0.1:8123/", "http://localhost:8123/",
          "http://127.0.0.1:8123@example.com/", "http://127.0.0.1:8123/path/", "http://127.0.0.10:8123/"})
    {
        EXPECT_FALSE(Source::local(url).has_value()) << url;
    }
}

TEST(UpdateState, ReadsBackWhatItWrote)
{
    State state = waiting("3.2.0");
    state.installing = "3.2.0";
    state.failedVersion = "3.1.5";
    state.failures = 1;
    state.failedAt = kNow - 5;
    state.told = "3.2.0";
    state.checkedAt = kNow;
    EXPECT_EQ(parseState(stateText(state)), state);
}

TEST(UpdateState, ADamagedFileIsAnEmptyOne)
{
    EXPECT_EQ(parseState(""), State{});
    EXPECT_EQ(parseState("[1, 2"), State{});
    EXPECT_EQ(parseState("[]"), State{});
    // Its version becomes part of a file's name; without a whole hash there is nothing to check it with.
    EXPECT_EQ(parseState(R"({"version": "..\\evil", "sha256": ")" + kHash + "\"}"), State{});
    EXPECT_EQ(parseState(R"({"version": "3.2.0", "sha256": "abc"})"), State{});
}

TEST(UpdateState, TheNewVersionStarted)
{
    State state = waiting("3.2.0");
    state.installing = "3.2.0";
    state.failedVersion = "3.2.0";
    state.failures = 1;
    state.told = "3.2.0";
    state.checkedAt = kNow;
    EXPECT_TRUE(settleAfterStart(state, version("3.2.0"), kNow));
    State after;
    after.told = "3.2.0";
    after.checkedAt = kNow;
    EXPECT_EQ(state, after);
    EXPECT_FALSE(settleAfterStart(state, version("3.2.0"), kNow)); // said once
}

TEST(UpdateState, ASetupRunByHandIsNotOurs)
{
    State state = waiting("3.2.0");
    EXPECT_FALSE(settleAfterStart(state, version("3.3.0"), kNow));
    EXPECT_TRUE(state.version.empty()); // older than what runs: it waits no more
}

// The loop this must never be: a setup that fails, the app back, the same setup again at once.
TEST(UpdateState, ASetupThatFailsIsTriedOnceMoreAndLeft)
{
    State state = waiting("3.2.0");
    EXPECT_EQ(installWait(state, kNow), 0s);

    state.installing = "3.2.0";
    EXPECT_EQ(installWait(state, kNow), std::nullopt); // it is running
    EXPECT_FALSE(settleAfterStart(state, version("3.1.0"), kNow));
    EXPECT_EQ(state.version, "3.2.0");
    EXPECT_EQ(installWait(state, kNow), std::chrono::seconds(6h));
    EXPECT_EQ(installWait(state, kNow + (5 * kHour)), std::chrono::seconds(1h));
    EXPECT_EQ(installWait(state, kNow + (6 * kHour)), 0s);
    EXPECT_EQ(installWait(state, kNow - kHour), 0s); // the clock was set back
    EXPECT_FALSE(givenUp(state));

    state.installing = "3.2.0";
    EXPECT_FALSE(settleAfterStart(state, version("3.1.0"), kNow + (7 * kHour)));
    EXPECT_TRUE(givenUp(state));
    EXPECT_EQ(installWait(state, kNow + (1'000 * kHour)), std::nullopt);
    EXPECT_EQ(state.version, "3.2.0"); // still there for the person

    // The next version starts clean.
    state.version = "3.2.1";
    EXPECT_FALSE(givenUp(state));
    EXPECT_EQ(installWait(state, kNow + (7 * kHour)), 0s);
    noteFailure(state, "3.2.1", kNow);
    EXPECT_FALSE(givenUp(state));
}

TEST(UpdateCheck, EveryFewHoursAndNeverAtTheStart)
{
    State state;
    EXPECT_EQ(nextCheck(state, kNow, 0, 0.0), 3min);
    EXPECT_EQ(nextCheck(state, kNow, 0, 1.0), 5min);
    state.checkedAt = kNow - kHour;
    EXPECT_EQ(nextCheck(state, kNow, 0, 0.0), 3h);
    EXPECT_LE(nextCheck(state, kNow, 0, 1.0), 4h);
    state.checkedAt = kNow - (4 * kHour) + 10;
    EXPECT_EQ(nextCheck(state, kNow, 0, 0.0), 3min);
    state.checkedAt = kNow - (100 * kHour);
    EXPECT_EQ(nextCheck(state, kNow, 0, 0.0), 3min);
    state.checkedAt = kNow + (100 * kHour); // the clock was set back
    EXPECT_EQ(nextCheck(state, kNow, 0, 0.0), 3min);
}

TEST(UpdateCheck, WaitsLongerEachTimeItDoesNotWork)
{
    const State state;
    EXPECT_EQ(nextCheck(state, kNow, 1, 0.0), 1h);
    EXPECT_EQ(nextCheck(state, kNow, 2, 0.0), 2h);
    EXPECT_EQ(nextCheck(state, kNow, 5, 0.0), 16h);
    EXPECT_EQ(nextCheck(state, kNow, 6, 0.0), 24h);
    EXPECT_EQ(nextCheck(state, kNow, 1'000'000, 0.0), 24h);
}

TEST(UpdateTelling, OnceForEachVersionAndAgainAnotherDay)
{
    State state;
    EXPECT_FALSE(worthTelling(state, kNow)) << "nothing waits";
    state.version = "3.3.1";
    state.sha256 = std::string(64, 'a');
    EXPECT_TRUE(worthTelling(state, kNow));
    state.told = "3.3.1";
    state.toldAt = kNow;
    EXPECT_FALSE(worthTelling(state, kNow + (4 * kHour)));
    EXPECT_TRUE(worthTelling(state, kNow + (20 * kHour)));
    EXPECT_TRUE(worthTelling(state, kNow - kHour)) << "the clock was set back";
    state.version = "3.3.2";
    EXPECT_TRUE(worthTelling(state, kNow + kHour)) << "another one";
    EXPECT_EQ(parseState(stateText(state)), state);
}

TEST(UpdateMoment, OnlyWhenNobodyIsInTheMiddleOfAnything)
{
    Moment moment;
    EXPECT_FALSE(isCalm(moment)); // in use
    moment.idle = 9min;
    EXPECT_FALSE(isCalm(moment));
    moment.idle = 10min;
    EXPECT_TRUE(isCalm(moment));
    for (bool Moment::* const obstacle :
         {&Moment::fullScreen, &Moment::lowBattery, &Moment::changing, &Moment::windowOpen})
    {
        Moment busy = moment;
        busy.*obstacle = true;
        EXPECT_FALSE(isCalm(busy));
        busy.signIn = true;
        EXPECT_FALSE(isCalm(busy));
    }
    EXPECT_TRUE(isCalm(Moment{.signIn = true}));
}

TEST(UpdateMoment, LooksAgainWhenThePersonCouldBeAway)
{
    EXPECT_EQ(askAgainIn(Moment{}), 10min);
    EXPECT_EQ(askAgainIn(Moment{.idle = 4min}), 6min);
    EXPECT_EQ(askAgainIn(Moment{.idle = 599s}), 1min);
    EXPECT_EQ(askAgainIn(Moment{.idle = 2h, .fullScreen = true}), 10min);
}

} // namespace
