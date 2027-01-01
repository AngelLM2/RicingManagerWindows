// What the panels of the bar say, without a window.

#include "PanelWords.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <string>

namespace
{

using namespace rmw::barapp;
using namespace std::chrono;
using rmw::providers::PowerLook;

TEST(PanelWords, TheBatteryInWords)
{
    PowerLook power{true, 64, false, false, false, minutes(245)};
    EXPECT_EQ(batteryWords(power, true), "64%, umas 4 horas");
    EXPECT_EQ(batteryWords(power, false), "64%, some 4 hours");
    power.left = minutes(70);
    EXPECT_EQ(batteryWords(power, false), "64%, about an hour");
    power.left = minutes(20);
    EXPECT_EQ(batteryWords(power, true), "64%, menos de uma hora");
    power.left.reset();
    EXPECT_EQ(batteryWords(power, true), "64%") << "Windows does not know yet: neither do we";
    power.pluggedIn = true;
    power.charging = true;
    EXPECT_EQ(batteryWords(power, true), "64%, carregando");
    power.charging = false;
    EXPECT_EQ(batteryWords(power, false), "64%, plugged in");
    power.percent = 100;
    EXPECT_EQ(batteryWords(power, true), "Cheia, na tomada");
}

TEST(PanelWords, WhenADayComes)
{
    EXPECT_EQ(whenWords(0, true), "hoje");
    EXPECT_EQ(whenWords(1, false), "tomorrow");
    EXPECT_EQ(whenWords(3, true), "em tr\u00EAs dias");
    EXPECT_EQ(whenWords(7, true), "em uma semana");
    EXPECT_EQ(whenWords(14, false), "in two weeks");
    EXPECT_EQ(whenWords(30, true), "em um m\u00EAs");
    EXPECT_EQ(whenWords(60, false), "in two months");
    EXPECT_EQ(whenWords(330, false), "in eleven months");
    EXPECT_EQ(whenWords(365, true), "em um ano");
    for (std::int64_t days = 0; days < 4000; ++days)
    {
        EXPECT_FALSE(whenWords(days, true).empty()) << days;
        EXPECT_FALSE(whenWords(days, false).empty()) << days;
    }
    EXPECT_EQ(wholeWeekday(4, true), "Quinta-feira");
    EXPECT_EQ(wholeWeekday(0, true), "Domingo");
    EXPECT_EQ(wholeWeekday(4, false), "Thursday");
}

TEST(CalendarDays, OnlyTodaysMonthHasToday)
{
    PersonalData data;
    data.countdowns[0] = {"Praia", "2027-02-14", "2026-12-31"};
    const year_month_day today = year{2026} / 12 / 31;
    const auto now = calendarOf(year{2026} / 12, today, false, data);
    ASSERT_EQ(now.size(), 42U);
    EXPECT_EQ(std::ranges::count(now, true, &CalendarDay::today), 1);
    EXPECT_TRUE(now[32].today);
    EXPECT_TRUE(now[0].rest);
    EXPECT_FALSE(now[1].rest);
    const auto later = calendarOf(year{2027} / 2, today, true, data);
    EXPECT_EQ(std::ranges::count(later, true, &CalendarDay::today), 0);
    EXPECT_EQ(later[0].day, 1U) << "a February that begins on a Monday";
    EXPECT_FALSE(later[0].faint);
    EXPECT_TRUE(later[13].marked);
    EXPECT_EQ(std::ranges::count(later, true, &CalendarDay::marked), 1);
    EXPECT_TRUE(later[5].rest);
    EXPECT_TRUE(later[6].rest);
}

TEST(Agenda, WhatIsComingAndWhatThereIsToDo)
{
    PersonalData data;
    data.countdowns[0] = {"Longe", "2027-06-01", ""};
    data.countdowns[1] = {"Passou", "2026-11-01", ""};
    data.countdowns[2] = {"", "2027-01-01", ""};
    data.countdowns[3] = {"Torto", "amanha", ""};
    data.tasks = {{"Feita", true}, {"Comprar", false}, {"Ligar", false}};
    const auto lines = agendaOf(data, year{2026} / 12 / 31, true, 4);
    ASSERT_EQ(lines.size(), 4U);
    EXPECT_EQ(lines[0].words, "1 de janeiro") << "one without a name is its day";
    EXPECT_EQ(lines[0].when, "amanh\u00E3");
    EXPECT_EQ(lines[1].words, "Longe");
    EXPECT_FALSE(lines[1].task.has_value());
    EXPECT_EQ(lines[2].task, 1U) << "what is not done comes first";
    EXPECT_EQ(lines[3].task, 2U);
    EXPECT_TRUE(agendaOf({}, year{2026} / 12 / 31, true, 4).empty());
}

} // namespace
