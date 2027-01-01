#pragma once

#include "Almanac.hpp"
#include "Personal.hpp"

#include "rmw/providers/Brightness.hpp"

#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

// What the panels of the bar say, worked out without Windows or a window: the tests read it.
namespace rmw::barapp
{

// "64%, good for some 4 hours"; "Full, plugged in".
[[nodiscard]] std::string batteryWords(const providers::PowerLook& power, bool portuguese);
// When a day comes, as one says it: "tomorrow", "in two weeks". `days`: 0 or more.
[[nodiscard]] std::string whenWords(std::int64_t days, bool portuguese);
// "Quinta-feira", "Thursday".
[[nodiscard]] std::string wholeWeekday(unsigned weekday, bool portuguese);

struct CalendarDay
{
    unsigned day = 1;
    bool today = false;
    bool faint = false;
    bool rest = false;   // Saturday, Sunday
    bool marked = false; // a countdown ends on it
};
// The six weeks of `month`.
[[nodiscard]] std::vector<CalendarDay> calendarOf(std::chrono::year_month month,
                                                  std::chrono::year_month_day today, bool mondayFirst,
                                                  const PersonalData& data);

// What the person wrote in their widgets, as the calendar shows it: what is coming first, then what there is
// to do.
struct AgendaLine
{
    std::string words;
    std::string when;                // of a countdown
    std::optional<std::size_t> task; // its place among the tasks
    bool done = false;
};
[[nodiscard]] std::vector<AgendaLine> agendaOf(const PersonalData& data, std::chrono::year_month_day today,
                                               bool portuguese, std::size_t most);

} // namespace rmw::barapp
