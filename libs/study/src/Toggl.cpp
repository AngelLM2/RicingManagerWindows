#include "rmw/study/Toggl.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <format>
#include <utility>

namespace rmw::study::toggl
{
namespace
{

constexpr std::string_view kMadeBy = "Ricing Manager";
constexpr std::size_t kMostProjects = 200;

std::string base64(std::string_view bytes)
{
    constexpr std::string_view kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string text;
    text.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3)
    {
        const auto byte = [&](std::size_t at) -> std::uint32_t {
            return at < bytes.size() ? static_cast<unsigned char>(bytes[at]) : 0U;
        };
        const std::uint32_t three = (byte(i) << 16U) | (byte(i + 1) << 8U) | byte(i + 2);
        text += kLetters[(three >> 18U) & 63U];
        text += kLetters[(three >> 12U) & 63U];
        text += i + 1 < bytes.size() ? kLetters[(three >> 6U) & 63U] : '=';
        text += i + 2 < bytes.size() ? kLetters[three & 63U] : '=';
    }
    return text;
}

json::Json entryOf(const Account& account, const Stretch& stretch, std::int64_t project)
{
    json::Json entry = {{"created_with", kMadeBy},
                        {"workspace_id", account.workspace},
                        {"start", stamp(stretch.start)},
                        {"description", stretch.name},
                        {"duration", -1}};
    // A project of another workspace, or one that is gone, would have the entry refused.
    const auto known = std::ranges::find(account.projects, project, &Project::id);
    if (known != account.projects.end() && known->workspace == account.workspace)
    {
        entry["project_id"] = project;
    }
    return entry;
}

std::string entries(const Account& account)
{
    return std::format("/api/v9/workspaces/{}/time_entries", account.workspace);
}

} // namespace

std::string authorization(std::string_view key)
{
    std::string both(key);
    both += ":api_token";
    std::string header = "Basic " + base64(both);
    std::ranges::fill(both, '\0');
    return header;
}

bool looksLikeKey(std::string_view key) noexcept
{
    return key.size() == 32 && std::ranges::all_of(key, [](char c) {
               return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
           });
}

Request who()
{
    return {"GET", "/api/v9/me?with_related_data=true", {}};
}

Request start(const Account& account, const Stretch& stretch, std::int64_t project)
{
    return {"POST", entries(account), json::dump(entryOf(account, stretch, project))};
}

Request stop(const Account& account, const Stretch& stretch)
{
    // (Not their "stop", which ends it when it is asked: this may be told of late.)
    return {"PUT", std::format("{}/{}", entries(account), stretch.entry),
            json::dump({{"workspace_id", account.workspace},
                        {"start", stamp(stretch.start)},
                        {"stop", stamp(stretch.end)},
                        {"duration", stretch.end - stretch.start}})};
}

Request whole(const Account& account, const Stretch& stretch, std::int64_t project)
{
    json::Json entry = entryOf(account, stretch, project);
    entry["stop"] = stamp(stretch.end);
    entry["duration"] = stretch.end - stretch.start;
    return {"POST", entries(account), json::dump(entry)};
}

Request look(const Stretch& stretch)
{
    return {"GET",
            std::format("/api/v9/me/time_entries?start_date={}&end_date={}", stamp(stretch.start - 60),
                        stamp(std::max(stretch.end, stretch.start) + 60)),
            {}};
}

std::optional<Account> accountFrom(std::string_view body)
{
    const auto read = json::parse(body);
    if (!read || !read->is_object())
    {
        return std::nullopt;
    }
    Account account;
    account.name = cleanName(json::stringOr(*read, "fullname", ""));
    account.workspace = json::intOr(*read, "default_workspace_id", 0);
    if (account.workspace <= 0)
    {
        return std::nullopt;
    }
    const json::Json projects = json::memberOr(*read, "projects", json::Json::array());
    for (const json::Json& one : projects.is_array() ? projects : json::Json::array())
    {
        if (!one.is_object() || !json::boolOr(one, "active", true) || account.projects.size() >= kMostProjects)
        {
            continue;
        }
        Project project{json::intOr(one, "id", 0), json::intOr(one, "workspace_id", 0),
                        cleanName(json::stringOr(one, "name", ""))};
        if (project.id > 0 && !project.name.empty())
        {
            account.projects.push_back(std::move(project));
        }
    }
    std::ranges::stable_sort(account.projects, {}, &Project::name);
    return account;
}

std::optional<std::int64_t> entryFrom(std::string_view body)
{
    const auto read = json::parse(body);
    const std::int64_t id = read && read->is_object() ? json::intOr(*read, "id", 0) : 0;
    return id > 0 ? std::optional(id) : std::nullopt;
}

std::optional<std::int64_t> sameIn(std::string_view body, const Stretch& stretch)
{
    const auto read = json::parse(body);
    if (!read || !read->is_array())
    {
        return std::nullopt;
    }
    for (const json::Json& one : *read)
    {
        if (!one.is_object())
        {
            continue;
        }
        const auto began = unstamp(json::stringOr(one, "start", ""));
        const std::int64_t id = json::intOr(one, "id", 0);
        if (id > 0 && began && std::abs(*began - stretch.start) <= 1 &&
            json::stringOr(one, "description", "") == stretch.name)
        {
            return id;
        }
    }
    return std::nullopt;
}

Answer read(int status) noexcept
{
    if (status >= 200 && status < 300)
    {
        return Answer::Good;
    }
    switch (status)
    {
    case 401:
    case 403:
        return Answer::BadKey;
    case 402: // the hour's requests are gone
    case 429:
        return Answer::Full;
    case 404:
    case 410:
        return Answer::Gone;
    default:
        return status >= 400 && status < 500 && status != 408 ? Answer::Refused : Answer::Trouble;
    }
}

Seconds wait(Answer answer, int failures) noexcept
{
    if (answer == Answer::Full)
    {
        return failures <= 1 ? 90 : 20 * 60;
    }
    constexpr std::array<Seconds, 6> kWaits = {15, 60, 5 * 60, 15 * 60, 30 * 60, 60 * 60};
    return kWaits[static_cast<std::size_t>(std::clamp(failures - 1, 0, static_cast<int>(kWaits.size()) - 1))];
}

Step stepFor(const Stretch& stretch) noexcept
{
    switch (stretch.sent)
    {
    case Sent::Unsure:
        return Step::Look;
    case Sent::Ends:
        return Step::Stop;
    default:
        return stretch.end == 0 ? Step::Start : Step::Whole;
    }
}

Next after(const Stretch& stretch, Step step, Answer answer, std::optional<std::int64_t> entry,
           bool asked) noexcept
{
    const bool over = stretch.end != 0;
    switch (answer)
    {
    case Answer::Good:
        if (step == Step::Stop || step == Step::Whole)
        {
            return {Sent::Done, step == Step::Stop ? stretch.entry : entry.value_or(0)};
        }
        // It is there; or nobody knows of it, and it is sent (again).
        if (!entry)
        {
            return {step == Step::Look ? Sent::Waits : Sent::Unsure, 0};
        }
        return {over ? Sent::Ends : Sent::Running, *entry};
    case Answer::Gone:
        // The person took it away there: it is theirs to take.
        return step == Step::Stop ? Next{Sent::Done, 0} : Next{Sent::No, 0};
    case Answer::Refused:
        return {Sent::No, 0};
    case Answer::BadKey:
    case Answer::Full:
        break;
    case Answer::Trouble:
        if (asked && (step == Step::Start || step == Step::Whole))
        {
            return {Sent::Unsure, 0};
        }
        break;
    }
    return {stretch.sent, stretch.entry};
}

std::string stamp(Seconds at)
{
    const std::chrono::sys_seconds time{std::chrono::seconds(at)};
    const auto day = std::chrono::floor<std::chrono::days>(time);
    const std::chrono::year_month_day date{day};
    const std::chrono::hh_mm_ss clock{time - day};
    return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z", static_cast<int>(date.year()),
                       static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()),
                       clock.hours().count(), clock.minutes().count(), clock.seconds().count());
}

std::optional<Seconds> unstamp(std::string_view text) noexcept
{
    // "2027-01-02T03:04:05", then "Z", "+00:00" or "-03:00" (and maybe parts of a second before it).
    const auto number = [&](std::size_t at, std::size_t digits) -> int {
        int value = 0;
        for (std::size_t i = at; i < at + digits; ++i)
        {
            if (i >= text.size() || text[i] < '0' || text[i] > '9')
            {
                return -1;
            }
            value = (value * 10) + (text[i] - '0');
        }
        return value;
    };
    if (text.size() < 20 || text[4] != '-' || text[7] != '-' || text[10] != 'T' || text[13] != ':' ||
        text[16] != ':')
    {
        return std::nullopt;
    }
    const int year = number(0, 4);
    const int month = number(5, 2);
    const int day = number(8, 2);
    const int hour = number(11, 2);
    const int minute = number(14, 2);
    const int second = number(17, 2);
    if (year < 0 || month < 0 || day < 0 || hour < 0 || minute < 0 || second < 0)
    {
        return std::nullopt;
    }
    const std::chrono::year_month_day date{std::chrono::year(year), std::chrono::month(static_cast<unsigned>(month)),
                                           std::chrono::day(static_cast<unsigned>(day))};
    if (!date.ok() || hour > 23 || minute > 59 || second > 60)
    {
        return std::nullopt;
    }
    std::size_t at = 19;
    if (text[at] == '.')
    {
        ++at;
        while (at < text.size() && text[at] >= '0' && text[at] <= '9')
        {
            ++at;
        }
    }
    Seconds off = 0;
    if (at >= text.size())
    {
        return std::nullopt;
    }
    if (text[at] == '+' || text[at] == '-')
    {
        const int hours = number(at + 1, 2);
        const int minutes = number(at + 4, 2);
        if (hours < 0 || minutes < 0 || text[at + 3] != ':')
        {
            return std::nullopt;
        }
        off = ((hours * 3'600) + (minutes * 60)) * (text[at] == '+' ? 1 : -1);
    }
    else if (text[at] != 'Z')
    {
        return std::nullopt;
    }
    return std::chrono::sys_days(date).time_since_epoch().count() * Seconds{86'400} + (hour * 3'600) + (minute * 60) +
           second - off;
}

} // namespace rmw::study::toggl
