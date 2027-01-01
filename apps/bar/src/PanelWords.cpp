#include "PanelWords.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <string_view>
#include <utility>

namespace rmw::barapp
{

using namespace std::chrono;

std::string batteryWords(const providers::PowerLook& power, bool portuguese)
{
    constexpr int kFull = 99;
    constexpr minutes kHour{60};
    if (power.pluggedIn && !power.charging && power.percent >= kFull)
    {
        return portuguese ? "Cheia, na tomada" : "Full, plugged in";
    }
    std::string words = std::format("{}%", power.percent);
    if (power.charging)
    {
        words += portuguese ? ", carregando" : ", charging";
    }
    else if (power.pluggedIn)
    {
        words += portuguese ? ", na tomada" : ", plugged in";
    }
    else if (power.left && *power.left < kHour)
    {
        words += portuguese ? ", menos de uma hora" : ", less than an hour";
    }
    else if (power.left)
    {
        const auto hours = (*power.left + kHour / 2) / kHour;
        words += hours <= 1   ? std::string(portuguese ? ", cerca de uma hora" : ", about an hour")
                 : portuguese ? std::format(", umas {} horas", hours)
                              : std::format(", some {} hours", hours);
    }
    return words;
}

std::string whenWords(std::int64_t days, bool portuguese)
{
    constexpr std::array<std::string_view, 12> kPt = {"zero", "um",   "dois", "tr\u00EAs", "quatro", "cinco",
                                                      "seis", "sete", "oito", "nove",      "dez",    "onze"};
    constexpr std::array<std::string_view, 12> kEn = {"zero", "one",   "two",   "three", "four", "five",
                                                      "six",  "seven", "eight", "nine",  "ten",  "eleven"};
    if (days <= 0)
    {
        return portuguese ? "hoje" : "today";
    }
    if (days == 1)
    {
        return portuguese ? "amanh\u00E3" : "tomorrow";
    }
    if (days < 7)
    {
        const auto many = static_cast<std::size_t>(days);
        return portuguese ? std::format("em {} dias", kPt.at(many)) : std::format("in {} days", kEn.at(many));
    }
    if (days < 11)
    {
        return portuguese ? "em uma semana" : "in a week";
    }
    if (days < 25)
    {
        const bool two = days < 18;
        return portuguese ? two ? "em duas semanas" : "em tr\u00EAs semanas"
               : two      ? "in two weeks"
                          : "in three weeks";
    }
    if (days < 45)
    {
        return portuguese ? "em um m\u00EAs" : "in a month";
    }
    if (const auto months = (days + 15) / 30; months < 12)
    {
        const auto many = static_cast<std::size_t>(months);
        return portuguese ? std::format("em {} meses", kPt.at(many))
                          : std::format("in {} months", kEn.at(many));
    }
    return days < 500   ? portuguese ? "em um ano" : "in a year"
           : portuguese ? "daqui a uns anos"
                        : "in some years";
}

std::string wholeWeekday(unsigned weekday, bool portuguese)
{
    std::string name(weekdayName(weekday, portuguese));
    if (portuguese)
    {
        if (weekday >= 1 && weekday <= 5)
        {
            name += "-feira";
        }
        if (!name.empty() && name[0] >= 'a' && name[0] <= 'z')
        {
            name[0] = static_cast<char>(name[0] - 'a' + 'A');
        }
    }
    return name;
}

std::vector<CalendarDay> calendarOf(year_month month, year_month_day today, bool mondayFirst,
                                    const PersonalData& data)
{
    std::vector<CalendarDay> out;
    const unsigned first = mondayFirst ? 1 : 0;
    const bool here = month.year() == today.year() && month.month() == today.month();
    const auto days = monthOf(here ? today : month / day{1}, first);
    for (std::size_t i = 0; i < days.size(); ++i)
    {
        const unsigned weekday = (static_cast<unsigned>(i) + first) % 7;
        CalendarDay one{days[i].day, here && days[i].today, days[i].faint, weekday == 0 || weekday == 6,
                        false};
        if (!one.faint)
        {
            const std::string name = dayText(month / day{one.day});
            one.marked = std::ranges::any_of(data.countdowns,
                                             [&](const auto& known) { return known.second.day == name; });
        }
        out.push_back(one);
    }
    return out;
}

std::vector<AgendaLine> agendaOf(const PersonalData& data, year_month_day today, bool portuguese,
                                 std::size_t most)
{
    std::vector<std::pair<std::int64_t, AgendaLine>> coming;
    for (const auto& [number, countdown] : data.countdowns)
    {
        const auto day = parseDay(countdown.day);
        const std::int64_t left = day ? daysBetween(today, *day) : -1;
        if (left >= 0)
        {
            const std::string title = !countdown.title.empty() ? countdown.title : longDay(*day, portuguese);
            coming.emplace_back(left, AgendaLine{title, whenWords(left, portuguese), std::nullopt, false});
        }
    }
    std::ranges::stable_sort(coming, {}, [](const auto& line) { return line.first; });
    std::vector<AgendaLine> out;
    // Both are seen: what is coming takes half of it at most when there is also something to do.
    const std::size_t half = data.tasks.empty() ? most : (most + 1) / 2;
    for (auto& [left, line] : coming)
    {
        if (out.size() < half)
        {
            out.push_back(std::move(line));
        }
    }
    for (const bool done : {false, true})
    {
        for (std::size_t i = 0; i < data.tasks.size() && out.size() < most; ++i)
        {
            if (data.tasks[i].done == done)
            {
                out.push_back({data.tasks[i].text, {}, i, done});
            }
        }
    }
    return out;
}

} // namespace rmw::barapp
