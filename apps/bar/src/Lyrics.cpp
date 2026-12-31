#include "Lyrics.hpp"

#include "rmw/json/Json.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <optional>
#include <utility>

namespace rmw::barapp
{
namespace
{

using json::Json;

constexpr double kSameLength = 3.5; // seconds: another cut of the song has its words elsewhere
constexpr std::size_t kMaxLines = 1'000;
constexpr double kSameRecording = 0.75; // seconds
constexpr std::size_t kMaxVersions = 20;
constexpr std::size_t kMaxLine = 300; // bytes

bool blank(char c) noexcept
{
    return c == ' ' || c == '\t' || c == '\r';
}

std::string_view trimmed(std::string_view text) noexcept
{
    while (!text.empty() && blank(text.front()))
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && blank(text.back()))
    {
        text.remove_suffix(1);
    }
    return text;
}

std::string lowered(std::string_view text)
{
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A'))
                                    : c; // the words looked for are plain
    });
    return out;
}

// Whether a word begins there (and ends, when `whole`): "live" is not in "alive".
bool speaksOf(std::string_view text, std::string_view word, bool whole) noexcept
{
    const auto letter = [&](std::size_t at) {
        return at < text.size() &&
               ((text[at] >= 'a' && text[at] <= 'z') || (text[at] >= '0' && text[at] <= '9'));
    };
    for (std::size_t at = text.find(word); at != std::string_view::npos; at = text.find(word, at + 1))
    {
        if ((at == 0 || !letter(at - 1)) && (!whole || !letter(at + word.size())))
        {
            return true;
        }
    }
    return false;
}

// "01:23.45" or "01:23": seconds.
std::optional<double> stampOf(std::string_view text) noexcept
{
    double whole = 0.0;
    double part = 0.0;
    double unit = 1.0;
    int colons = 0;
    bool digits = false;
    bool after = false;
    for (const char c : text)
    {
        if (c >= '0' && c <= '9')
        {
            digits = true;
            if (after)
            {
                unit /= 10.0;
                whole += unit * (c - '0');
            }
            else
            {
                part = (part * 10.0) + (c - '0');
            }
        }
        else if (c == ':' && !after && digits)
        {
            ++colons;
            whole = (whole + part) * 60.0;
            part = 0.0;
        }
        else if (c == '.' && !after && colons > 0)
        {
            after = true;
        }
        else
        {
            return std::nullopt;
        }
    }
    const double seconds = whole + part;
    return colons > 0 && colons < 3 && seconds < 86'400.0 ? std::optional(seconds) : std::nullopt;
}

} // namespace

std::vector<LyricLine> linesOfLrc(std::string_view text)
{
    std::vector<LyricLine> lines;
    while (!text.empty() && lines.size() < kMaxLines)
    {
        const std::size_t end = text.find('\n');
        std::string_view row = trimmed(text.substr(0, end));
        text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
        std::vector<double> stamps; // a line sung more than once has as many
        while (row.starts_with('['))
        {
            const std::size_t close = row.find(']');
            const auto at =
                close == std::string_view::npos ? std::nullopt : stampOf(row.substr(1, close - 1));
            if (!at)
            {
                stamps.clear(); // "[ar:somebody]"
                row = {};
                break;
            }
            stamps.push_back(*at);
            row = trimmed(row.substr(close + 1));
        }
        for (const double at : stamps)
        {
            if (row.size() <= kMaxLine)
            {
                lines.push_back({at, std::string(row)});
            }
        }
    }
    std::ranges::stable_sort(lines, {}, &LyricLine::at);
    // Quiet twice in a row is quiet once.
    const auto twice = std::ranges::unique(
        lines, [](const LyricLine& a, const LyricLine& b) { return a.text.empty() && b.text.empty(); });
    lines.erase(twice.begin(), twice.end());
    const bool words = std::ranges::any_of(lines, [](const LyricLine& line) { return !line.text.empty(); });
    return words ? lines : std::vector<LyricLine>{};
}

std::vector<LyricVersion> versionsFromJson(std::string_view text)
{
    std::vector<LyricVersion> versions;
    const auto parsed = json::parse(text, {.maxBytes = std::size_t{4} << 20});
    if (!parsed || !parsed->is_array())
    {
        return versions;
    }
    for (const Json& song : *parsed)
    {
        const std::string words = song.is_object() ? json::stringOr(song, "syncedLyrics", "") : std::string();
        if (words.empty() || versions.size() >= kMaxVersions)
        {
            continue;
        }
        const Json duration = json::memberOr(song, "duration", Json());
        const double length = duration.is_number() ? duration.get<double>() : 0.0;
        // The same recording is there again and again, sent by many people: the first of each is enough.
        if (std::ranges::any_of(versions, [length](const LyricVersion& known) {
                return std::abs(known.length - length) < kSameRecording;
            }))
        {
            continue;
        }
        if (auto lines = linesOfLrc(words); !lines.empty())
        {
            versions.push_back({length, std::move(lines)});
        }
    }
    return versions;
}

const std::vector<LyricLine>& versionFor(const std::vector<LyricVersion>& versions,
                                         double lengthSeconds) noexcept
{
    static const std::vector<LyricLine> kNone;
    const LyricVersion* best = nullptr;
    double nearest = kSameLength;
    for (const LyricVersion& version : versions)
    {
        const double away =
            lengthSeconds > 0.0 && version.length > 0.0 ? std::abs(version.length - lengthSeconds) : 0.0;
        if (away < nearest)
        {
            best = &version;
            nearest = away;
        }
        if (nearest <= 0.0)
        {
            break;
        }
    }
    return best != nullptr ? best->lines : kNone;
}

std::string plainTitle(std::string_view title)
{
    // What is in brackets goes when it speaks of the recording, not of the song.
    constexpr std::array<std::string_view, 14> kAbout = {
        "official", "video", "audio",   "lyric",    "letra", "legendado", "visuali",
        "remaster", "feat",  "version", "explicit", "clipe", "remix",     "prod"};
    constexpr std::array<std::string_view, 7> kAboutWhole = {"hd", "hq", "4k", "ft", "mv", "live", "ao vivo"};
    // And so does what comes after a dash: "- 2011 Remaster", "- Live at Somewhere".
    constexpr std::array<std::string_view, 7> kAfter = {"remaster", "version",   "official", "ao vivo",
                                                        "live at",  "live from", "live in"};
    std::string out(title);
    for (const auto& [opens, closes] : {std::pair{'(', ')'}, std::pair{'[', ']'}})
    {
        std::size_t from = out.find(opens);
        while (from != std::string::npos)
        {
            const std::size_t to = out.find(closes, from);
            const std::size_t count = to == std::string::npos ? out.size() - from : to - from + 1;
            const std::string part = lowered(std::string_view(out).substr(from, count));
            const bool about =
                std::ranges::any_of(kAbout,
                                    [&](std::string_view word) { return speaksOf(part, word, false); }) ||
                std::ranges::any_of(kAboutWhole,
                                    [&](std::string_view word) { return speaksOf(part, word, true); });
            if (about)
            {
                out.erase(from, count);
            }
            from = from + 1 < out.size() ? out.find(opens, about ? from : from + 1) : std::string::npos;
        }
    }
    if (const std::size_t dash = out.rfind(" - "); dash != std::string::npos && dash > 0)
    {
        const std::string part = lowered(std::string_view(out).substr(dash + 3));
        if (trimmed(part) == "live" ||
            std::ranges::any_of(kAfter, [&](std::string_view word) { return speaksOf(part, word, false); }))
        {
            out.erase(dash);
        }
    }
    if (const std::size_t bar = out.find(" | "); bar != std::string::npos && bar > 0)
    {
        out.erase(bar);
    }
    const std::string_view left = trimmed(out);
    return std::string(left.empty() ? trimmed(title) : left);
}

std::string plainArtist(std::string_view artist)
{
    std::string_view out = trimmed(artist);
    for (const std::string_view end : {std::string_view(" - Topic"), std::string_view("VEVO")})
    {
        if (out.size() > end.size() && out.ends_with(end))
        {
            out = trimmed(out.substr(0, out.size() - end.size()));
        }
    }
    return std::string(out);
}

int lineAt(const std::vector<LyricLine>& lines, double seconds) noexcept
{
    int now = -1;
    for (const LyricLine& line : lines)
    {
        if (line.at > seconds)
        {
            break;
        }
        ++now;
    }
    return now;
}

double positionNow(const providers::MediaState& song) noexcept
{
    double position = song.positionSeconds;
    if (song.playing)
    {
        const std::chrono::duration<double> since = std::chrono::system_clock::now() - song.at;
        position += std::max(0.0, since.count());
    }
    return song.lengthSeconds > 0.0 ? std::clamp(position, 0.0, song.lengthSeconds) : std::max(0.0, position);
}

} // namespace rmw::barapp
