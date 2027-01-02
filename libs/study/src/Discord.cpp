#include "rmw/study/Discord.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <utility>

namespace rmw::study::discord
{
namespace
{

constexpr std::size_t kMostBody = 64U * 1024U;
constexpr std::size_t kHead = 8;
constexpr std::size_t kLongestLine = 120; // characters; theirs is 128
constexpr Seconds kWindow = 20;           // five changes in it
constexpr std::size_t kInWindow = 4;      // one left for the person's own programs

std::string length(Seconds seconds, bool /*portuguese*/)
{
    const Seconds minutes = seconds / 60;
    return minutes >= 60 ? std::format("{}h{:02}", minutes / 60, minutes % 60) : std::format("{} min", minutes);
}

// No longer than `most` characters, and no half of one.
std::string cut(std::string text, std::size_t most)
{
    std::size_t characters = 0;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if ((static_cast<unsigned char>(text[i]) & 0xC0U) != 0x80U && ++characters > most)
        {
            text.resize(i);
            break;
        }
    }
    return text;
}

json::Json toJson(const Card& card)
{
    return {{"shown", card.shown},
            {"kind", toString(card.kind)},
            {"name", card.name},
            {"first", card.first},
            {"second", card.second},
            {"clock", card.clock},
            {"days", card.days}};
}

Card cardFrom(const json::Json& kept, const Card& otherwise)
{
    if (!kept.is_object())
    {
        return otherwise;
    }
    Card card;
    card.shown = json::boolOr(kept, "shown", otherwise.shown);
    card.kind = kindFrom(json::stringOr(kept, "kind", "")).value_or(otherwise.kind);
    card.name = cut(json::stringOr(kept, "name", otherwise.name), kLongestLine);
    card.first = cut(json::stringOr(kept, "first", otherwise.first), kLongestLine);
    card.second = cut(json::stringOr(kept, "second", otherwise.second), kLongestLine);
    card.clock = json::boolOr(kept, "clock", otherwise.clock);
    card.days = static_cast<int>(std::clamp<std::int64_t>(json::intOr(kept, "days", otherwise.days), 0, kMostDays));
    return card;
}

} // namespace

std::string_view toString(Kind kind) noexcept
{
    switch (kind)
    {
    case Kind::Listening:
        return "listening";
    case Kind::Watching:
        return "watching";
    case Kind::Competing:
        return "competing";
    case Kind::Playing:
        break;
    }
    return "playing";
}

std::optional<Kind> kindFrom(std::string_view name) noexcept
{
    for (const Kind kind : {Kind::Playing, Kind::Listening, Kind::Watching, Kind::Competing})
    {
        if (toString(kind) == name)
        {
            return kind;
        }
    }
    return std::nullopt;
}

Settings defaults(bool portuguese)
{
    Settings settings;
    settings.focus = {.first = portuguese ? "Estudando {matéria}" : "Studying {subject}",
                      .second = portuguese ? "{hoje} hoje" : "{today} today"};
    settings.rest = {.first = portuguese ? "Na pausa" : "On a break", .second = ""};
    settings.other = {.shown = false, .first = portuguese ? "Deixando o PC bonito" : "Making the PC pretty", .second = ""};
    return settings;
}

json::Json toJson(const Settings& settings)
{
    return {{"on", settings.on},
            {"focus", toJson(settings.focus)},
            {"rest", toJson(settings.rest)},
            {"other", toJson(settings.other)}};
}

Settings settingsFrom(const json::Json& kept, const Settings& otherwise)
{
    if (!kept.is_object())
    {
        return otherwise;
    }
    Settings settings;
    settings.on = json::boolOr(kept, "on", otherwise.on);
    settings.focus = cardFrom(json::memberOr(kept, "focus", json::Json()), otherwise.focus);
    settings.rest = cardFrom(json::memberOr(kept, "rest", json::Json()), otherwise.rest);
    settings.other = cardFrom(json::memberOr(kept, "other", json::Json()), otherwise.other);
    return settings;
}

std::string filled(std::string_view words, const Moment& moment)
{
    struct Name
    {
        std::string_view name;
        int what;
    };
    constexpr std::array<Name, 8> kNames = {{{"{subject}", 0},
                                             {"{matéria}", 0},
                                             {"{materia}", 0},
                                             {"{today}", 1},
                                             {"{hoje}", 1},
                                             {"{round}", 2},
                                             {"{rodada}", 2},
                                             {"{ciclo}", 2}}};
    std::string text;
    for (std::size_t i = 0; i < words.size();)
    {
        const auto name = std::ranges::find_if(kNames, [&](const Name& one) { return words.substr(i).starts_with(one.name); });
        if (name == kNames.end())
        {
            text += words[i++];
            continue;
        }
        switch (name->what)
        {
        case 0:
            text += moment.subject;
            break;
        case 1:
            text += length(moment.today, moment.portuguese);
            break;
        default:
            text += std::format("{}", moment.round);
            break;
        }
        i += name->name.size();
    }
    // What was left with nothing beside it.
    std::string clean;
    for (const char c : text)
    {
        if (c != ' ' || (!clean.empty() && clean.back() != ' '))
        {
            clean += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
        }
    }
    while (!clean.empty() && (clean.back() == ' ' || clean.back() == '-' || clean.back() == ':'))
    {
        clean.pop_back();
    }
    return cut(std::move(clean), kLongestLine);
}

std::optional<Activity> activityFor(const Settings& settings, const Moment& moment)
{
    if (!settings.on)
    {
        return std::nullopt;
    }
    const bool focus = moment.phase == Phase::Focus && moment.runs;
    const bool rest = (moment.phase == Phase::Rest || moment.phase == Phase::LongRest) && moment.runs;
    const Card& card = focus ? settings.focus : rest ? settings.rest : settings.other;
    if (!card.shown)
    {
        return std::nullopt;
    }
    Activity activity;
    activity.kind = card.kind;
    activity.name = filled(card.name, moment);
    activity.first = filled(card.first, moment);
    activity.second = filled(card.second, moment);
    if (activity.first.empty())
    {
        std::swap(activity.first, activity.second);
    }
    if (activity.first.empty() && activity.name.empty())
    {
        return std::nullopt;
    }
    if (card.clock)
    {
        constexpr Seconds kDay = 24LL * 60 * 60;
        activity.began = std::max<Seconds>(1, moment.began - (card.days * kDay));
        activity.ends = (focus || rest) && card.days == 0 ? moment.ends : 0; // (from long ago it only goes up)
    }
    return activity;
}

std::string packed(Opcode opcode, std::string_view body)
{
    std::string bytes;
    bytes.reserve(kHead + body.size());
    for (const std::uint32_t number : {static_cast<std::uint32_t>(opcode), static_cast<std::uint32_t>(body.size())})
    {
        for (int shift = 0; shift < 32; shift += 8)
        {
            bytes += static_cast<char>((number >> static_cast<unsigned>(shift)) & 0xFFU);
        }
    }
    bytes += body;
    return bytes;
}

Result<std::optional<Packet>> unpack(std::string& bytes)
{
    if (bytes.size() < kHead)
    {
        return std::optional<Packet>();
    }
    const auto number = [&](std::size_t at) {
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < 4; ++i)
        {
            value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + i])) << (8U * i);
        }
        return value;
    };
    const std::uint32_t opcode = number(0);
    const std::uint32_t size = number(4);
    if (opcode > static_cast<std::uint32_t>(Opcode::Pong) || size > kMostBody)
    {
        return fail(ErrorCode::InvalidData, "what answered is not Discord");
    }
    if (bytes.size() < kHead + size)
    {
        return std::optional<Packet>();
    }
    Packet packet{static_cast<Opcode>(opcode), bytes.substr(kHead, size)};
    bytes.erase(0, kHead + size);
    return std::optional(std::move(packet));
}

bool looksLikeApp(std::string_view id) noexcept
{
    return id.size() >= 17 && id.size() <= 20 &&
           std::ranges::all_of(id, [](char c) { return c >= '0' && c <= '9'; });
}

std::string hello(std::string_view app)
{
    return packed(Opcode::Handshake, json::dump({{"v", 1}, {"client_id", app}}));
}

std::string show(const std::optional<Activity>& activity, std::uint32_t process, std::uint64_t number)
{
    json::Json shown; // null: nothing
    if (activity)
    {
        // (A line of one letter is refused.)
        const auto line = [](const std::string& text) { return text.size() < 2 ? text + " " : text; };
        shown = {{"type", static_cast<int>(activity->kind)}, {"instance", false}};
        if (!activity->name.empty())
        {
            shown["name"] = line(activity->name);
        }
        if (!activity->first.empty())
        {
            shown["details"] = line(activity->first);
        }
        if (!activity->second.empty())
        {
            shown["state"] = line(activity->second);
        }
        if (activity->began > 0)
        {
            shown["timestamps"]["start"] = activity->began * 1'000;
            if (activity->ends > activity->began)
            {
                shown["timestamps"]["end"] = activity->ends * 1'000;
            }
        }
    }
    return packed(Opcode::Frame, json::dump({{"cmd", "SET_ACTIVITY"},
                                             {"args", {{"pid", process}, {"activity", std::move(shown)}}},
                                             {"nonce", std::format("rmw-{}", number)}}));
}

Seconds Pace::at(Seconds now) const noexcept
{
    return m_last.size() < kInWindow ? now : std::max(now, m_last.front() + kWindow);
}

void Pace::sent(Seconds now)
{
    m_last.push_back(now);
    if (m_last.size() > kInWindow)
    {
        m_last.erase(m_last.begin());
    }
}

} // namespace rmw::study::discord
