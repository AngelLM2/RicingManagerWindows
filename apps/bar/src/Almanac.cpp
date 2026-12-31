#include "Almanac.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <numbers>
#include <vector>

namespace rmw::barapp
{
namespace
{

using namespace std::chrono;

constexpr std::array<std::string_view, 12> kMonthsEn = {"January",   "February", "March",    "April",
                                                        "May",       "June",     "July",     "August",
                                                        "September", "October",  "November", "December"};
constexpr std::array<std::string_view, 12> kMonthsPt = {"janeiro",  "fevereiro", "mar\u00E7o", "abril",
                                                        "maio",     "junho",     "julho",      "agosto",
                                                        "setembro", "outubro",   "novembro",   "dezembro"};
constexpr std::array<std::string_view, 7> kDaysEn = {"Sunday",   "Monday", "Tuesday", "Wednesday",
                                                     "Thursday", "Friday", "Saturday"};
constexpr std::array<std::string_view, 7> kDaysPt = {"domingo", "segunda", "ter\u00E7a", "quarta",
                                                     "quinta",  "sexta",   "s\u00E1bado"};
constexpr std::array<std::string_view, 7> kLettersEn = {"S", "M", "T", "W", "T", "F", "S"};
constexpr std::array<std::string_view, 7> kLettersPt = {"D", "S", "T", "Q", "Q", "S", "S"};

std::vector<int> numbersOf(std::string_view text, std::string_view separators)
{
    std::vector<int> out;
    for (std::size_t from = 0; from <= text.size() && out.size() < 4;)
    {
        const std::size_t to = std::min(text.find_first_of(separators, from), text.size());
        int value = 0;
        const char* const begin = text.data() + from;
        const char* const end = text.data() + to;
        const auto [stop, error] = std::from_chars(begin, end, value);
        if (error != std::errc{} || stop != end || value < 0)
        {
            return {};
        }
        out.push_back(value);
        from = to + 1;
    }
    return out;
}

std::optional<year_month_day> dayFrom(int y, int m, int d) noexcept
{
    if (y < 1900 || y > 2200 || m < 1 || m > 12 || d < 1 || d > 31)
    {
        return std::nullopt;
    }
    const year_month_day day{year{y}, month{static_cast<unsigned>(m)},
                             std::chrono::day{static_cast<unsigned>(d)}};
    return day.ok() ? std::optional(day) : std::nullopt;
}

} // namespace

std::array<MonthDay, 42> monthOf(year_month_day today, unsigned firstWeekday)
{
    const sys_days first = today.year() / today.month() / 1;
    const unsigned before = (weekday(first).c_encoding() + 7U - (firstWeekday % 7U)) % 7U;
    std::array<MonthDay, 42> out{};
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        const year_month_day day{first + days(static_cast<int>(i) - static_cast<int>(before))};
        out[i] = {static_cast<unsigned>(day.day()), day == today, day.month() != today.month()};
    }
    return out;
}

double moonAge(sys_seconds when) noexcept
{
    // How far the Moon is ahead of the Sun along the sky (Meeus' formulas, their largest terms): good to an
    // hour.
    constexpr sys_seconds kEpoch = sys_days(year{2000} / 1 / 1) + hours(12);
    const double d = duration<double, days::period>(when - kEpoch).count();
    const auto wave = [](double degrees) { return std::sin(degrees * std::numbers::pi / 180.0); };
    const double sunMean = 357.5291 + (0.98560028 * d);
    const double sun = sunMean + (1.9148 * wave(sunMean)) + (0.0200 * wave(2.0 * sunMean)) + 282.9372;
    const double moonMean = 134.9634 + (13.06499295 * d);
    const double moon = 218.3165 + (13.17639648 * d);
    const double apart = moon - (280.4665 + (0.98564736 * d));
    const double there = moon + (6.2888 * wave(moonMean)) + (1.2740 * wave((2.0 * apart) - moonMean)) +
                         (0.6583 * wave(2.0 * apart)) + (0.2136 * wave(2.0 * moonMean)) -
                         (0.1851 * wave(sunMean));
    const double age = (there - sun) / 360.0;
    return age - std::floor(age);
}

double moonLight(double age) noexcept
{
    return (1.0 - std::cos(age * 2.0 * std::numbers::pi)) / 2.0;
}

std::string_view moonName(double age, bool portuguese) noexcept
{
    constexpr std::array<std::string_view, 8> kEn = {"New moon",       "Waxing crescent", "First quarter",
                                                     "Waxing gibbous", "Full moon",       "Waning gibbous",
                                                     "Last quarter",   "Waning crescent"};
    constexpr std::array<std::string_view, 8> kPt = {"Lua nova",         "Lua crescente", "Quarto crescente",
                                                     "Crescente gibosa", "Lua cheia",     "Minguante gibosa",
                                                     "Quarto minguante", "Lua minguante"};
    const auto at = static_cast<std::size_t>(std::floor((age * 8.0) + 0.5)) % 8;
    return portuguese ? kPt[at] : kEn[at];
}

std::optional<year_month_day> parseDay(std::string_view text) noexcept
{
    try
    {
        const auto parts = numbersOf(text, "-");
        return parts.size() == 3 ? dayFrom(parts[0], parts[1], parts[2]) : std::nullopt;
    }
    catch (...) // out of memory
    {
        return std::nullopt;
    }
}

std::optional<year_month_day> readDay(std::string_view text, year_month_day today, bool portuguese) noexcept
{
    while (!text.empty() && text.front() == ' ')
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ')
    {
        text.remove_suffix(1);
    }
    if (const auto exact = parseDay(text))
    {
        return exact;
    }
    try
    {
        auto parts = numbersOf(text, "/.- ");
        if (parts.size() != 2 && parts.size() != 3)
        {
            return std::nullopt;
        }
        int d = portuguese ? parts[0] : parts[1];
        int m = portuguese ? parts[1] : parts[0];
        if (m > 12 && d <= 12)
        {
            std::swap(d, m); // written the other way round
        }
        if (parts.size() == 3)
        {
            return dayFrom(parts[2] < 100 ? 2000 + parts[2] : parts[2], m, d);
        }
        const int thisYear = static_cast<int>(today.year());
        const auto day = dayFrom(thisYear, m, d);
        return day && *day < today ? dayFrom(thisYear + 1, m, d) : day;
    }
    catch (...) // out of memory
    {
        return std::nullopt;
    }
}

std::string dayText(year_month_day day)
{
    return std::format("{:04}-{:02}-{:02}", static_cast<int>(day.year()), static_cast<unsigned>(day.month()),
                       static_cast<unsigned>(day.day()));
}

std::string longDay(year_month_day day, bool portuguese)
{
    const std::string_view name = monthName(static_cast<unsigned>(day.month()), portuguese);
    return portuguese ? std::format("{} de {}", static_cast<unsigned>(day.day()), name)
                      : std::format("{} {}", name, static_cast<unsigned>(day.day()));
}

std::string_view monthName(unsigned month, bool portuguese) noexcept
{
    const std::size_t at = (month + 11U) % 12U;
    return portuguese ? kMonthsPt[at] : kMonthsEn[at];
}

std::string_view weekdayName(unsigned weekday, bool portuguese) noexcept
{
    return portuguese ? kDaysPt[weekday % 7U] : kDaysEn[weekday % 7U];
}

std::string_view weekdayLetter(unsigned weekday, bool portuguese) noexcept
{
    return portuguese ? kLettersPt[weekday % 7U] : kLettersEn[weekday % 7U];
}

std::int64_t daysBetween(year_month_day from, year_month_day to) noexcept
{
    return (sys_days(to) - sys_days(from)).count();
}

} // namespace rmw::barapp
