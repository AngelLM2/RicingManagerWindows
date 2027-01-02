#include "rmw/study/Journal.hpp"

#include <algorithm>
#include <format>
#include <map>
#include <set>
#include <utility>

namespace rmw::study
{
namespace
{

constexpr std::size_t kMostSubjects = 40;
constexpr std::size_t kMostStretches = 6'000; // years of them
constexpr std::size_t kLongestName = 60;      // characters
constexpr Seconds kShortest = 20;             // a stretch shorter than this was a wrong click
constexpr Seconds kDay = 86'400;

std::int64_t dayOf(Seconds at, Seconds offset) noexcept
{
    const Seconds local = at + offset;
    return local >= 0 ? local / kDay : ((local + 1) / kDay) - 1;
}

std::string_view toString(Sent sent) noexcept
{
    constexpr std::array<std::string_view, 6> kNames = {"no", "waits", "running", "ends", "unsure", "done"};
    return kNames[static_cast<std::size_t>(sent)];
}

Sent sentFrom(std::string_view name) noexcept
{
    for (const Sent sent : {Sent::Waits, Sent::Running, Sent::Ends, Sent::Unsure, Sent::Done})
    {
        if (toString(sent) == name)
        {
            return sent;
        }
    }
    return Sent::No;
}

} // namespace

domain::Color colorOfSubject(std::size_t number) noexcept
{
    constexpr std::array<domain::Color, 8> kColors = {{{0x7C, 0x6C, 0xF0, 255},
                                                       {0xF0, 0x7A, 0x6C, 255},
                                                       {0x3F, 0xB6, 0x8B, 255},
                                                       {0xF2, 0xB1, 0x3D, 255},
                                                       {0x4D, 0xA3, 0xF0, 255},
                                                       {0xE0, 0x6C, 0xB8, 255},
                                                       {0x6F, 0xB8, 0x4A, 255},
                                                       {0x9A, 0x8C, 0x7E, 255}}};
    return kColors[number % kColors.size()];
}

std::string cleanName(std::string_view name)
{
    std::string clean;
    std::size_t characters = 0;
    bool space = false;
    for (const char c : name)
    {
        const auto byte = static_cast<unsigned char>(c);
        if (byte <= 0x20 || byte == 0x7F)
        {
            space = !clean.empty();
            continue;
        }
        const bool starts = (byte & 0xC0U) != 0x80U; // the first byte of a character
        if (starts && characters + (space ? 1 : 0) >= kLongestName)
        {
            break;
        }
        if (space)
        {
            clean += ' ';
            ++characters;
            space = false;
        }
        characters += starts ? 1 : 0;
        clean += c;
    }
    return clean;
}

const Subject* Journal::subject(std::string_view id) const noexcept
{
    const auto found = std::ranges::find(m_subjects, id, &Subject::id);
    return found == m_subjects.end() ? nullptr : &*found;
}

std::string Journal::add(std::string_view name, std::optional<domain::Color> color)
{
    const std::string clean = cleanName(name);
    if (clean.empty())
    {
        return {};
    }
    if (const auto known = std::ranges::find(m_subjects, clean, &Subject::name); known != m_subjects.end())
    {
        return known->id;
    }
    if (m_subjects.size() >= kMostSubjects)
    {
        return {};
    }
    Subject added;
    added.id = std::format("s{}", m_next);
    added.name = clean;
    added.color = color.value_or(colorOfSubject(static_cast<std::size_t>(m_next - 1)));
    ++m_next;
    m_subjects.push_back(added);
    return added.id;
}

bool Journal::rename(std::string_view id, std::string_view name)
{
    const auto found = std::ranges::find(m_subjects, id, &Subject::id);
    const std::string clean = cleanName(name);
    if (found == m_subjects.end() || clean.empty() ||
        std::ranges::any_of(m_subjects, [&](const Subject& one) { return one.name == clean && one.id != id; }))
    {
        return false;
    }
    found->name = clean;
    return true;
}

bool Journal::paint(std::string_view id, const domain::Color& color)
{
    const auto found = std::ranges::find(m_subjects, id, &Subject::id);
    if (found == m_subjects.end())
    {
        return false;
    }
    found->color = color;
    found->color.a = 255;
    return true;
}

bool Journal::link(std::string_view id, std::int64_t project)
{
    const auto found = std::ranges::find(m_subjects, id, &Subject::id);
    if (found == m_subjects.end() || project < 0)
    {
        return false;
    }
    found->project = project;
    return true;
}

bool Journal::remove(std::string_view id)
{
    return std::erase_if(m_subjects, [&](const Subject& one) { return one.id == id; }) > 0;
}

void Journal::began(const Event& event, bool send)
{
    const Subject* of = subject(event.subject);
    Stretch stretch;
    stretch.start = event.start;
    stretch.subject = event.subject;
    stretch.name = of != nullptr ? of->name : std::string();
    stretch.sent = send ? Sent::Waits : Sent::No;
    m_stretches.push_back(std::move(stretch));
    trim();
}

void Journal::ended(const Event& event)
{
    for (auto one = m_stretches.rbegin(); one != m_stretches.rend(); ++one)
    {
        if (one->end != 0 || one->start != event.start)
        {
            continue;
        }
        one->end = std::max(event.end, event.start);
        if (one->sent == Sent::Running)
        {
            one->sent = Sent::Ends;
        }
        else if (one->end - one->start < kShortest)
        {
            // Nothing worth keeping, and nobody was told of it.
            if (one->sent != Sent::Unsure)
            {
                m_stretches.erase(std::next(one).base());
            }
        }
        return;
    }
}

std::optional<std::size_t> Journal::waiting() const noexcept
{
    for (std::size_t i = 0; i < m_stretches.size(); ++i)
    {
        const Sent sent = m_stretches[i].sent;
        if (sent == Sent::Waits || sent == Sent::Ends || sent == Sent::Unsure)
        {
            return i;
        }
    }
    return std::nullopt;
}

void Journal::change(std::size_t place, Sent sent, std::int64_t entry)
{
    if (place < m_stretches.size())
    {
        m_stretches[place].sent = sent;
        m_stretches[place].entry = entry;
    }
}

void Journal::forgetToggl()
{
    for (Stretch& one : m_stretches)
    {
        one.sent = one.sent == Sent::Done ? Sent::Done : Sent::No;
        one.entry = 0;
    }
    for (Subject& one : m_subjects)
    {
        one.project = 0;
    }
}

Summary Journal::summary(Seconds now, Seconds offset) const
{
    Summary summary;
    summary.all = m_before;
    const std::int64_t today = dayOf(now, offset);
    std::set<std::int64_t> days;
    std::map<std::string, Share> shares;
    for (const Stretch& one : m_stretches)
    {
        const Seconds end = one.end == 0 ? now : one.end;
        const Seconds length = std::clamp<Seconds>(end - one.start, 0, kDay);
        // (All of it is of the day it began: who studies past midnight is still on that day.)
        const std::int64_t day = dayOf(one.start, offset);
        if (length < kShortest || day > today)
        {
            continue;
        }
        summary.all += length;
        days.insert(day);
        if (today - day >= 7)
        {
            continue;
        }
        summary.week[static_cast<std::size_t>(6 - (today - day))] += length;
        const Subject* of = subject(one.subject);
        Share& share = shares[one.subject];
        share.subject = one.subject;
        share.name = of != nullptr ? of->name : one.name;
        share.seconds += length;
    }
    summary.today = summary.week[6];
    for (std::int64_t day = days.contains(today) ? today : today - 1; days.contains(day); --day)
    {
        ++summary.streak;
    }
    for (auto& [id, share] : shares)
    {
        summary.shares.push_back(std::move(share));
    }
    std::ranges::stable_sort(summary.shares, std::ranges::greater{}, &Share::seconds);
    return summary;
}

void Journal::trim()
{
    if (m_stretches.size() > kMostStretches)
    {
        for (std::size_t i = 0; i < m_stretches.size() - kMostStretches; ++i)
        {
            m_before += std::max<Seconds>(0, m_stretches[i].end - m_stretches[i].start);
        }
        m_stretches.erase(m_stretches.begin(),
                          m_stretches.begin() + static_cast<std::ptrdiff_t>(m_stretches.size() - kMostStretches));
    }
}

json::Json Journal::toJson() const
{
    json::Json subjects = json::Json::array();
    for (const Subject& one : m_subjects)
    {
        subjects.push_back(
            {{"id", one.id}, {"name", one.name}, {"color", one.color.toHex()}, {"project", one.project}});
    }
    json::Json stretches = json::Json::array();
    for (const Stretch& one : m_stretches)
    {
        json::Json written = {{"start", one.start}, {"end", one.end}, {"subject", one.subject}, {"name", one.name}};
        if (one.sent != Sent::No)
        {
            written["sent"] = toString(one.sent);
            written["entry"] = one.entry;
        }
        stretches.push_back(std::move(written));
    }
    return {{"subjects", std::move(subjects)}, {"stretches", std::move(stretches)}, {"next", m_next}, {"before", m_before}};
}

Journal Journal::fromJson(const json::Json& kept)
{
    Journal journal;
    if (!kept.is_object())
    {
        return journal;
    }
    journal.m_before = std::clamp<Seconds>(json::intOr(kept, "before", 0), 0, 1'000'000'000);
    journal.m_next = std::clamp<std::int64_t>(json::intOr(kept, "next", 1), 1, 1'000'000);
    const json::Json subjects = json::memberOr(kept, "subjects", json::Json::array());
    for (const json::Json& one : subjects.is_array() ? subjects : json::Json::array())
    {
        Subject read;
        read.id = one.is_object() ? json::stringOr(one, "id", "") : std::string();
        read.name = one.is_object() ? cleanName(json::stringOr(one, "name", "")) : std::string();
        if (read.id.empty() || read.id.size() > 16 || read.name.empty() || journal.subject(read.id) != nullptr ||
            journal.m_subjects.size() >= kMostSubjects)
        {
            continue;
        }
        if (const auto color = domain::Color::parse(json::stringOr(one, "color", "")))
        {
            read.color = *color;
        }
        read.project = std::max<std::int64_t>(0, json::intOr(one, "project", 0));
        journal.m_subjects.push_back(std::move(read));
    }
    const json::Json stretches = json::memberOr(kept, "stretches", json::Json::array());
    for (const json::Json& one : stretches.is_array() ? stretches : json::Json::array())
    {
        if (!one.is_object())
        {
            continue;
        }
        Stretch read;
        read.start = json::intOr(one, "start", 0);
        read.end = json::intOr(one, "end", 0);
        if (read.start <= 0 || (read.end != 0 && (read.end < read.start || read.end - read.start > kDay)))
        {
            continue;
        }
        read.subject = json::stringOr(one, "subject", "");
        read.name = cleanName(json::stringOr(one, "name", ""));
        read.sent = sentFrom(json::stringOr(one, "sent", ""));
        read.entry = std::max<std::int64_t>(0, json::intOr(one, "entry", 0));
        journal.m_stretches.push_back(std::move(read));
    }
    std::ranges::stable_sort(journal.m_stretches, {}, &Stretch::start);
    journal.trim();
    return journal;
}

} // namespace rmw::study
