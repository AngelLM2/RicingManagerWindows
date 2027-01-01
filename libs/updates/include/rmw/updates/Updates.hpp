#pragma once

#include "rmw/base/Error.hpp"
#include "rmw/domain/SemVer.hpp"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Updates of the app itself (ADR-0031), decided without Windows and without a network: each release on
// GitHub carries its setup and a SHA256SUMS.txt that names it, and that file is all the app needs to read.
namespace rmw::updates
{

// ---- what the release says -----------------------------------------------------------------------

struct Offer
{
    domain::SemVer version;
    std::string sha256; // 64 lower-case hex digits
};

// "RicingManager-3.2.0-setup.exe"
[[nodiscard]] std::string installerName(const domain::SemVer& version);
// SHA256SUMS.txt ("<sha256>  <file>" per line): the one setup in it. Other files of the release are skipped;
// two setups, or none, is a file we do not understand.
[[nodiscard]] Result<Offer> parseChecksums(std::string_view text);

// ---- where it comes from -------------------------------------------------------------------------

// An address taken apart once: what was checked is exactly what is connected to.
struct Address
{
    bool secure = true;
    std::string host;
    std::uint16_t port = 443;
    std::string path;

    friend bool operator==(const Address&, const Address&) = default;
};

class Source
{
public:
    [[nodiscard]] static Source github() { return {}; }
    // The system tests' own server: only "http://127.0.0.1:<port>/", else nothing.
    [[nodiscard]] static std::optional<Source> local(std::string_view url);

    [[nodiscard]] bool isLocal() const noexcept { return !m_local.empty(); }
    [[nodiscard]] std::string checksumsUrl() const;
    [[nodiscard]] std::string installerUrl(const domain::SemVer& version) const;
    // Where `url` (ours, or where a redirect points) leads, or nothing when we do not go there: only HTTPS,
    // on its usual port, to github.com and the hosts GitHub keeps files on.
    [[nodiscard]] std::optional<Address> address(std::string_view url) const;

private:
    Source() = default;
    std::string m_local; // empty: GitHub
    std::uint16_t m_port = 0;
};

// What is new in a version, for people.
[[nodiscard]] std::string releasePage(std::string_view version);

// ---- what is remembered (<data>\updates\state.json) -------------------------------------------------

struct State
{
    std::string version; // its setup was downloaded, checked, and waits
    std::string sha256;
    std::string installing; // its setup was started, and how that went is not known yet
    std::string failedVersion;
    int failures = 0; // of `failedVersion`
    std::int64_t failedAt = 0;
    std::string told; // the person was told it is ready
    std::int64_t toldAt = 0;
    std::int64_t checkedAt = 0;

    friend bool operator==(const State&, const State&) = default;
};

// A damaged file is an empty state: the worst it costs is one more download.
[[nodiscard]] State parseState(std::string_view text);
[[nodiscard]] std::string stateText(const State& state);

// The core started, as `current`: whether the setup it had started brought this version, or failed; and a
// setup that is no longer newer waits no more. True: the app was just updated.
[[nodiscard]] bool settleAfterStart(State& state, const domain::SemVer& current, std::int64_t now);
void noteFailure(State& state, std::string_view version, std::int64_t now);
// It failed too often: only the person installs it now.
[[nodiscard]] bool givenUp(const State& state) noexcept;
// Until the waiting setup may be installed by itself (0: now); nothing when it may not.
[[nodiscard]] std::optional<std::chrono::seconds> installWait(const State& state, std::int64_t now) noexcept;

// ---- when ----------------------------------------------------------------------------------------

// Until the next look for a new version: a few minutes after the start at the soonest, some hours after the
// last one that worked; `failures` in a row wait longer each time. `spread` (0 to 1) keeps every PC from
// asking at once.
[[nodiscard]] std::chrono::seconds nextCheck(const State& state, std::int64_t now, int failures,
                                             double spread) noexcept;

// Whether the person is to hear, on the screen, of the version that waits: once, and again another day.
[[nodiscard]] bool worthTelling(const State& state, std::int64_t now) noexcept;

struct Moment
{
    bool signIn = false; // the session just began: nobody is in the middle of anything
    std::chrono::seconds idle{0};
    bool fullScreen = false;
    bool lowBattery = false;
    bool changing = false;   // a look is going on or coming off
    bool windowOpen = false; // the settings window
};

[[nodiscard]] bool isCalm(const Moment& moment) noexcept;
// Until it is worth asking again: when the person could have been away for long enough, never every minute.
[[nodiscard]] std::chrono::seconds askAgainIn(const Moment& moment) noexcept;

} // namespace rmw::updates
