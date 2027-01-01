#include "Panels.hpp"

#include "CalendarPanel.hpp"
#include "ControlPanel.hpp"
#include "PluginPanel.hpp"
#include "WorkspacesWidget.hpp"

namespace rmw::barapp
{
namespace
{

bool g_ours = true; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): UI thread

} // namespace

void setOurPanels(bool ours) noexcept
{
    g_ours = ours;
}

bool ourPanels() noexcept
{
    return g_ours;
}

bool openPanel(PanelPage page, const Instance& bar)
{
    if (!g_ours)
    {
        return false;
    }
    void* const window = barWindowOf(bar);
    switch (page)
    {
    case PanelPage::Internet:
        return ControlPanel::instance().toggle(*bar, window, "internet");
    case PanelPage::Sound:
        return ControlPanel::instance().toggle(*bar, window, "sound");
    case PanelPage::Battery:
        return ControlPanel::instance().toggle(*bar, window, "battery");
    case PanelPage::Calendar:
        return CalendarPanel::instance().toggle(*bar, window, "calendar");
    }
    return false;
}

void shutdownPanels()
{
    ControlPanel::instance().shutdown();
    CalendarPanel::instance().shutdown();
    PluginPanel::instance().forget();
}

} // namespace rmw::barapp
