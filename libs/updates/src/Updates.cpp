#include "rmw/updates/Updates.hpp"

#include "rmw/base/Limits.hpp"
#include "rmw/json/Json.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <utility>

namespace rmw::updates
{
namespace
{

using namespace std::chrono_literals;

constexpr std::string_view kProject = "https://github.com/AngelLM2/RicingManagerWindows/releases";
constexpr std::string_view kNameStart = "RicingManager-";
constexpr std::string_view kNameEnd = "-setup.exe";
constexpr std::string_view kSecure = "https://";
constexpr std::string_view kLocal = "http://127.0.0.1:";
constexpr std::string_view kFilesHosts = ".githubusercontent.com";
constexpr std::size_t kSha256Chars = 64;

constexpr int kMaxFailures = 2;
constexpr std::chrono::seconds kAfterFailure = 6h;
constexpr std::chrono::seconds kFirstCheck = 3min;
constexpr std::chrono::seconds kCheckEvery = 4h;
constexpr std::chrono::seconds kLongest = 24h; // between two looks, however many failed
constexpr std::chrono::seconds kTellAgain = 20h;
constexpr std::chrono::seconds kFirstRetry = 1h;
constexpr std::chrono::seconds kAway = 10min;
constexpr std::chrono::seconds kAskAtLeast = 1min;

constexpr bool isDigit(char c) noexcept
{
    return c >= '0' && c <= '9';
}

std::optional<std::string> sha256Of(std::string_view text)
{
    if (text.size() != kSha256Chars)
    {
        return std::nullopt;
    }
    std::string hash;
    hash.reserve(text.size());
    for (const char c : text)
    {
        if (isDigit(c) || (c >= 'a' && c <= 'f'))
        {
            hash += c;
        }
        else if (c >= 'A' && c <= 'F')
        {
            hash += static_cast<char>(c - 'A' + 'a');
        }
        else
        {
            return std::nullopt;
        }
    }
    return hash;
}

// A version as we write it ourselves ("3.2.0"): it becomes part of a file's name and of an address.
std::optional<domain::SemVer> plainVersion(std::string_view text)
{
    auto version = domain::SemVer::parse(text);
    if (!version || !version->prerelease.empty() || version->toString() != text)
    {
        return std::nullopt;
    }
    return std::move(*version);
}

// What follows the host: printable, without what an address escapes or a parser may read in another way.
std::optional<std::string> pathOf(std::string_view text)
{
    text = text.substr(0, text.find('#'));
    if (text.empty())
    {
        return std::string("/");
    }
    if (text.front() != '/' ||
        std::ranges::any_of(text, [](char c) { return c <= ' ' || c > '~' || c == '\\' || c == '"'; }))
    {
        return std::nullopt;
    }
    return std::string(text);
}

std::string keptVersion(const json::Json& object, std::string_view key)
{
    std::string text = json::stringOr(object, key, "");
    return plainVersion(text) ? text : std::string();
}

} // namespace

std::string installerName(const domain::SemVer& version)
{
    return std::format("{}{}{}", kNameStart, version.toString(), kNameEnd);
}

Result<Offer> parseChecksums(std::string_view text)
{
    if (text.size() > limits::kUpdateChecksumsMaxBytes)
    {
        return fail(ErrorCode::LimitExceeded, "SHA256SUMS.txt is too large");
    }
    std::optional<Offer> offer;
    while (!text.empty())
    {
        const std::size_t end = text.find('\n');
        std::string_view line = text.substr(0, end);
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
        if (line.ends_with('\r'))
        {
            line.remove_suffix(1);
        }
        // "<hash>  <name>", or "<hash> *<name>" as sha256sum writes it in binary mode.
        if (line.size() < kSha256Chars + 2 || line[kSha256Chars] != ' ' ||
            (line[kSha256Chars + 1] != ' ' && line[kSha256Chars + 1] != '*'))
        {
            continue;
        }
        std::string_view name = line.substr(kSha256Chars + 2);
        if (!name.starts_with(kNameStart) || !name.ends_with(kNameEnd) ||
            name.size() <= kNameStart.size() + kNameEnd.size())
        {
            continue;
        }
        name.remove_prefix(kNameStart.size());
        name.remove_suffix(kNameEnd.size());
        auto version = plainVersion(name);
        auto hash = sha256Of(line.substr(0, kSha256Chars));
        if (!version || !hash)
        {
            return fail(ErrorCode::InvalidData, "SHA256SUMS.txt names a setup that does not read");
        }
        if (offer)
        {
            return fail(ErrorCode::InvalidData, "SHA256SUMS.txt names more than one setup");
        }
        offer = Offer{std::move(*version), std::move(*hash)};
    }
    if (!offer)
    {
        return fail(ErrorCode::InvalidData, "SHA256SUMS.txt names no setup");
    }
    return std::move(*offer);
}

std::optional<Source> Source::local(std::string_view url)
{
    if (!url.starts_with(kLocal) || !url.ends_with('/'))
    {
        return std::nullopt;
    }
    const std::string_view port = url.substr(kLocal.size(), url.size() - kLocal.size() - 1);
    std::uint16_t number = 0;
    const auto [ptr, ec] = std::from_chars(port.data(), port.data() + port.size(), number);
    if (ec != std::errc{} || ptr != port.data() + port.size() || number == 0)
    {
        return std::nullopt;
    }
    Source source;
    source.m_local = std::string(url);
    source.m_port = number;
    return source;
}

std::string Source::checksumsUrl() const
{
    return isLocal() ? m_local + "SHA256SUMS.txt"
                     : std::format("{}/latest/download/SHA256SUMS.txt", kProject);
}

std::string Source::installerUrl(const domain::SemVer& version) const
{
    return isLocal()
               ? m_local + installerName(version)
               : std::format("{}/download/v{}/{}", kProject, version.toString(), installerName(version));
}

std::optional<Address> Source::address(std::string_view url) const
{
    if (url.size() > limits::kUpdateUrlMaxChars)
    {
        return std::nullopt;
    }
    if (isLocal())
    {
        if (!url.starts_with(m_local))
        {
            return std::nullopt;
        }
        auto path = pathOf(url.substr(m_local.size() - 1));
        return path ? std::optional(Address{false, "127.0.0.1", m_port, std::move(*path)}) : std::nullopt;
    }
    if (!url.starts_with(kSecure))
    {
        return std::nullopt;
    }
    url.remove_prefix(kSecure.size());
    const std::size_t end = url.find_first_of("/?#");
    std::string host(url.substr(0, end));
    for (char& c : host)
    {
        if (c >= 'A' && c <= 'Z')
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
        // A user, a port, an escape: nothing GitHub sends us to has one.
        if (!isDigit(c) && !(c >= 'a' && c <= 'z') && c != '-' && c != '.')
        {
            return std::nullopt;
        }
    }
    if (host != "github.com" && !(host.ends_with(kFilesHosts) && host.size() > kFilesHosts.size()))
    {
        return std::nullopt;
    }
    auto path = pathOf(end == std::string_view::npos ? std::string_view() : url.substr(end));
    return path ? std::optional(Address{true, std::move(host), 443, std::move(*path)}) : std::nullopt;
}

std::string releasePage(std::string_view version)
{
    return std::format("{}/tag/v{}", kProject, version);
}

State parseState(std::string_view text)
{
    State state;
    const auto parsed = json::parse(text);
    if (!parsed || !parsed->is_object())
    {
        return state;
    }
    state.version = keptVersion(*parsed, "version");
    if (auto hash = sha256Of(json::stringOr(*parsed, "sha256", "")); hash && !state.version.empty())
    {
        state.sha256 = std::move(*hash);
    }
    else
    {
        state.version.clear();
    }
    state.installing = keptVersion(*parsed, "installing");
    state.failedVersion = keptVersion(*parsed, "failedVersion");
    if (!state.failedVersion.empty())
    {
        state.failures =
            static_cast<int>(std::clamp<std::int64_t>(json::intOr(*parsed, "failures", 0), 0, kMaxFailures));
        state.failedAt = json::intOr(*parsed, "failedAt", 0);
    }
    state.told = keptVersion(*parsed, "told");
    state.toldAt = json::intOr(*parsed, "toldAt", 0);
    state.checkedAt = json::intOr(*parsed, "checkedAt", 0);
    return state;
}

std::string stateText(const State& state)
{
    return json::dumpPretty(json::Json{{"version", state.version},
                                       {"sha256", state.sha256},
                                       {"installing", state.installing},
                                       {"failedVersion", state.failedVersion},
                                       {"failures", state.failures},
                                       {"failedAt", state.failedAt},
                                       {"told", state.told},
                                       {"toldAt", state.toldAt},
                                       {"checkedAt", state.checkedAt}});
}

bool settleAfterStart(State& state, const domain::SemVer& current, std::int64_t now)
{
    const auto reached = [&current](const std::string& text) {
        const auto version = plainVersion(text);
        return version && *version <= current;
    };
    bool updated = false;
    if (!state.installing.empty())
    {
        updated = reached(state.installing);
        if (!updated)
        {
            noteFailure(state, state.installing, now);
        }
        state.installing.clear();
    }
    if (reached(state.version))
    {
        state.version.clear();
        state.sha256.clear();
    }
    if (reached(state.failedVersion))
    {
        state.failedVersion.clear();
        state.failures = 0;
        state.failedAt = 0;
    }
    return updated;
}

void noteFailure(State& state, std::string_view version, std::int64_t now)
{
    if (state.failedVersion != version)
    {
        state.failedVersion = std::string(version);
        state.failures = 0;
    }
    state.failures = std::min(state.failures + 1, kMaxFailures);
    state.failedAt = now;
}

bool givenUp(const State& state) noexcept
{
    return !state.version.empty() && state.version == state.failedVersion && state.failures >= kMaxFailures;
}

std::optional<std::chrono::seconds> installWait(const State& state, std::int64_t now) noexcept
{
    if (state.version.empty() || !state.installing.empty() || givenUp(state))
    {
        return std::nullopt;
    }
    // A clock set back does not hold it for longer than it was meant to.
    if (state.version != state.failedVersion || now < state.failedAt ||
        now - state.failedAt >= kAfterFailure.count())
    {
        return 0s;
    }
    return kAfterFailure - std::chrono::seconds(now - state.failedAt);
}

std::chrono::seconds nextCheck(const State& state, std::int64_t now, int failures, double spread) noexcept
{
    std::chrono::seconds wait = kFirstCheck;
    if (failures > 0)
    {
        wait = std::min(kFirstRetry * (1LL << std::min(failures - 1, 8)), kLongest);
    }
    else if (state.checkedAt > 0 && state.checkedAt <= now && now - state.checkedAt < kCheckEvery.count())
    {
        wait = std::max(kFirstCheck, kCheckEvery - std::chrono::seconds(now - state.checkedAt));
    }
    const double most = static_cast<double>(std::max<std::int64_t>(wait.count() / 8, 120));
    return wait + std::chrono::seconds(static_cast<std::int64_t>(most * std::clamp(spread, 0.0, 1.0)));
}

bool worthTelling(const State& state, std::int64_t now) noexcept
{
    return !state.version.empty() &&
           (state.told != state.version || state.toldAt > now || now - state.toldAt >= kTellAgain.count());
}

bool isCalm(const Moment& moment) noexcept
{
    return !moment.fullScreen && !moment.lowBattery && !moment.changing && !moment.windowOpen &&
           (moment.signIn || moment.idle >= kAway);
}

std::chrono::seconds askAgainIn(const Moment& moment) noexcept
{
    // Away already: something else is in the way, and it is not worth looking at more often than this.
    return moment.idle >= kAway ? kAway : std::max(kAway - moment.idle, kAskAtLeast);
}

} // namespace rmw::updates
