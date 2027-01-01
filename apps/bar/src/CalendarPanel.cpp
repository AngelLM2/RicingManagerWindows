#include "CalendarPanel.hpp"

#include "Widgets.hpp"

#include "rmw/base/Utf.hpp"
#include "rmw/platform/Apps.hpp"

#include <windows.h>

#include <array>
#include <format>
#include <memory>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Struct;
using slint::interpreter::Value;
using namespace std::chrono_literals;

constexpr std::size_t kMostLines = 5;
constexpr std::size_t kMostWords = 120; // bytes of a line

Value text(std::string_view words)
{
    return Value(slint::SharedString(words));
}

Value modelOf(std::vector<Value> rows)
{
    return Value(
        std::shared_ptr<slint::Model<Value>>(std::make_shared<slint::VectorModel<Value>>(std::move(rows))));
}

std::chrono::year_month_day today()
{
    SYSTEMTIME now{};
    GetLocalTime(&now);
    return std::chrono::year_month_day{std::chrono::year{now.wYear}, std::chrono::month{now.wMonth},
                                       std::chrono::day{now.wDay}};
}

bool weekBeginsOnMonday()
{
    std::array<wchar_t, 4> first{};
    return GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK, first.data(),
                           static_cast<int>(first.size())) > 0 &&
           first[0] == L'0';
}

// "dezembro de 2026", "December 2026".
std::string monthText(std::chrono::year_month month, bool portuguese, bool first)
{
    std::string name(monthName(static_cast<unsigned>(month.month()), portuguese));
    if (first && !name.empty() && name[0] >= 'a' && name[0] <= 'z')
    {
        name[0] = static_cast<char>(name[0] - 'a' + 'A');
    }
    return std::format("{}{}{}", name, portuguese ? " de " : " ", static_cast<int>(month.year()));
}

} // namespace

CalendarPanel& CalendarPanel::instance()
{
    static CalendarPanel panel;
    return panel;
}

void CalendarPanel::made()
{
    answers("turn", [this](std::span<const Value> arguments) {
        const int by = arguments.empty() ? 0 : static_cast<int>(arguments[0].to_number().value_or(0.0));
        const auto next =
            by == 0 ? m_today.year() / m_today.month() : m_month + std::chrono::months(by > 0 ? 1 : -1);
        constexpr int kOldest = 1900;
        constexpr int kLatest = 2200;
        if (static_cast<int>(next.year()) >= kOldest && static_cast<int>(next.year()) <= kLatest)
        {
            m_month = next;
            tellMonth();
        }
    });
    answers("toggled", [this](std::span<const Value> arguments) {
        const auto row = arguments.empty() ? std::nullopt : arguments[0].to_number();
        if (!row || *row < 0 || *row >= static_cast<double>(m_agenda.size()))
        {
            return;
        }
        const AgendaLine line = m_agenda[static_cast<std::size_t>(*row)];
        if (line.task)
        {
            // By its words too: another widget may have taken one away.
            Personal::instance().change([&](PersonalData& data) {
                if (*line.task < data.tasks.size() && data.tasks[*line.task].text == line.words)
                {
                    data.tasks[*line.task].done = !data.tasks[*line.task].done;
                }
            });
        }
    });
    answers("open-page", [this](auto) {
        hide();
        platform::openInBackground(L"ms-actioncenter:", "bar: calendar");
    });
}

void CalendarPanel::turned(std::string_view /*page*/)
{
    const bool pt = portuguese();
    say("agenda-title", pt ? "Para lembrar" : "To remember");
    say("today-words", pt ? "Hoje" : "Today");
    say("before-words", pt ? "M\u00EAs anterior" : "Month before");
    say("after-words", pt ? "M\u00EAs seguinte" : "Month after");
    say("notifications", pt ? "Notifica\u00E7\u00F5es do Windows" : "Windows' notifications");
}

void CalendarPanel::opening()
{
    m_today = today();
    m_month = m_today.year() / m_today.month();
    tellDay();
    tellMonth();
    tellAgenda();
    if (m_subscription == 0)
    {
        m_subscription = Personal::instance().subscribe([this] {
            tellMonth();
            tellAgenda();
        });
    }
    // Left open past midnight.
    m_midnight.start(slint::TimerMode::Repeated, 20s, [this] {
        if (const auto now = today(); now != m_today)
        {
            m_today = now;
            tellDay();
            tellMonth();
            tellAgenda();
        }
    });
}

void CalendarPanel::closed()
{
    m_midnight.stop();
    if (m_subscription != 0)
    {
        Personal::instance().unsubscribe(std::exchange(m_subscription, 0));
    }
}

void CalendarPanel::tellDay()
{
    const bool pt = portuguese();
    const auto weekday = std::chrono::weekday(std::chrono::sys_days(m_today)).c_encoding();
    say("number", std::to_string(static_cast<unsigned>(m_today.day())));
    say("weekday", wholeWeekday(weekday, pt));
    say("date", monthText(m_today.year() / m_today.month(), pt, false));
}

void CalendarPanel::tellMonth()
{
    const bool pt = portuguese();
    const bool monday = weekBeginsOnMonday();
    say("month", monthText(m_month, pt, true));
    set("away", Value(m_month != m_today.year() / m_today.month()));
    std::vector<Value> letters;
    for (unsigned i = 0; i < 7; ++i)
    {
        letters.emplace_back(text(weekdayLetter((i + (monday ? 1U : 0U)) % 7, pt)));
    }
    set("letters", modelOf(std::move(letters)));
    std::vector<Value> days;
    for (const CalendarDay& day : calendarOf(m_month, m_today, monday, Personal::instance().data()))
    {
        days.emplace_back(Struct{{"day", Value(static_cast<double>(day.day))},
                                 {"today", Value(day.today)},
                                 {"faint", Value(day.faint)},
                                 {"rest", Value(day.rest)},
                                 {"marked", Value(day.marked)}});
    }
    set("days", modelOf(std::move(days)));
}

void CalendarPanel::tellAgenda()
{
    const std::size_t before = m_agenda.size();
    m_agenda = agendaOf(Personal::instance().data(), m_today, portuguese(), kMostLines);
    std::vector<Value> rows;
    for (const AgendaLine& line : m_agenda)
    {
        rows.emplace_back(Struct{{"words", text(utf8Prefix(line.words, kMostWords))},
                                 {"note", text(line.when)},
                                 {"task", Value(line.task.has_value())},
                                 {"done", Value(line.done)}});
    }
    set("agenda", modelOf(std::move(rows)));
    if (before != m_agenda.size())
    {
        rowsChanged();
    }
}

} // namespace rmw::barapp
