#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// Days, months and the moon. No Windows, no clock of its own: what it is asked for is handed to it.
namespace rmw::barapp
{

struct MonthDay
{
    unsigned day = 1;
    bool today = false;
    bool faint = false; // of the month before or after
};

// Six weeks that hold the month of `today`, from `firstWeekday` (0 Sunday, 1 Monday).
[[nodiscard]] std::array<MonthDay, 42> monthOf(std::chrono::year_month_day today, unsigned firstWeekday);

// How old the moon is, 0..1 of its round: 0 new, 0.5 full. Good to a few hours.
[[nodiscard]] double moonAge(std::chrono::sys_seconds when) noexcept;
// The part of its face that is lit, 0..1.
[[nodiscard]] double moonLight(double age) noexcept;
[[nodiscard]] std::string_view moonName(double age, bool portuguese) noexcept;

// "2027-03-01"; nothing for anything else.
[[nodiscard]] std::optional<std::chrono::year_month_day> parseDay(std::string_view text) noexcept;
// What a person writes: "1/3/2027", "01/03" (the next one), "2027-03-01". Day first in Portuguese, month
// first in English when both could be.
[[nodiscard]] std::optional<std::chrono::year_month_day> readDay(std::string_view text,
                                                                 std::chrono::year_month_day today,
                                                                 bool portuguese) noexcept;
[[nodiscard]] std::string dayText(std::chrono::year_month_day day);

// "1 de marco", "March 1": the month by its name.
[[nodiscard]] std::string longDay(std::chrono::year_month_day day, bool portuguese);
[[nodiscard]] std::string_view monthName(unsigned month, bool portuguese) noexcept;     // 1..12
[[nodiscard]] std::string_view weekdayName(unsigned weekday, bool portuguese) noexcept; // 0 Sunday
[[nodiscard]] std::string_view weekdayLetter(unsigned weekday, bool portuguese) noexcept;

// Days from one to the other; below 0 when it was before.
[[nodiscard]] std::int64_t daysBetween(std::chrono::year_month_day from,
                                       std::chrono::year_month_day to) noexcept;

} // namespace rmw::barapp
