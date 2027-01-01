#pragma once

#include "BarPanel.hpp"
#include "PanelWords.hpp"

#include <chrono>
#include <vector>

namespace rmw::barapp
{

// The month, and what the person wrote down for the days to come (apps/bar/ui/calendar.slint).
class CalendarPanel final : public BarPanel
{
public:
    static CalendarPanel& instance();

private:
    CalendarPanel()
        : BarPanel("calendar")
    {
    }

    void made() override;
    void opening() override;
    [[nodiscard]] bool ready() const override { return true; }
    void turned(std::string_view page) override;
    void closed() override;

    void tellDay();
    void tellMonth();
    void tellAgenda();

    std::chrono::year_month_day m_today{};
    std::chrono::year_month m_month{};
    std::vector<AgendaLine> m_agenda;
    std::size_t m_subscription = 0;
    slint::Timer m_midnight;
};

} // namespace rmw::barapp
