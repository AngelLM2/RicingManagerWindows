#include "TrayPanel.hpp"

#include "EmbeddedUi.hpp"
#include "Widgets.hpp"

#include <cmath>
#include <string>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr double kGap = 8.0; // from the bar, logical px

} // namespace

std::unique_ptr<TrayPanel> TrayPanel::create(Events events)
{
    Menu made = makeMenu(std::string(trayPanelSource()), "tray panel");
    if (made.window == nullptr)
    {
        return nullptr;
    }
    std::unique_ptr<TrayPanel> panel(new TrayPanel());
    panel->m_instance = std::move(made.instance);
    panel->m_window = made.window;
    panel->m_events = std::move(events);
    TrayPanel* self = panel.get();
    auto& instance = *panel->m_instance;
    instance->set_property("heading",
                           Value(slint::SharedString(portuguese() ? "Em segundo plano" : "In the background")));
    instance->set_callback("act", [self](std::span<const Value> arguments) {
        const auto index = arguments.size() == 2 ? arguments[0].to_number() : std::nullopt;
        const auto kind = arguments.size() == 2 ? arguments[1].to_number() : std::nullopt;
        if (index && kind && self->m_events.act)
        {
            self->m_events.act(static_cast<int>(*index), static_cast<int>(*kind));
        }
        return Value();
    });
    instance->set_callback("dismiss", [self](std::span<const Value>) {
        self->hide();
        return Value();
    });
    panel->m_window->setOnHidden([self] {
        if (self->m_events.opened)
        {
            self->m_events.opened(false);
        }
    });
    instance->show(); // prepared, not shown: MenuWindow shows it on toggle()
    return panel;
}

TrayPanel::~TrayPanel()
{
    m_events = {};
    if (m_instance)
    {
        (*m_instance)->hide();
    }
}

void TrayPanel::setIcons(const Value& icons)
{
    (*m_instance)->set_property("icons", icons);
}

void TrayPanel::refit()
{
    if (shown())
    {
        m_rect = wanted();
        m_window->moveTo(m_rect);
    }
}

void TrayPanel::toggle(const slint::interpreter::ComponentInstance& bar, void* barWindow)
{
    if (shown())
    {
        hide();
        return;
    }
    if (barWindow == nullptr || m_window->closedByThisClick())
    {
        return; // the button went down with the panel open: that closed it
    }
    m_anchor = anchorOf(barWindow);
    if (m_anchor.bar.empty())
    {
        return;
    }
    m_look = lookOf(bar);
    wear(**m_instance, m_look, m_look.radius);
    MenuPlace place;
    m_rect = wanted();
    place.rect = m_rect;
    place.scale = m_anchor.scale;
    place.from = m_look.edge;
    place.radius = m_look.radius;
    m_window->showAt(place, barWindow);
    if (m_events.opened)
    {
        m_events.opened(true);
    }
}

bar::Rect TrayPanel::wanted() const
{
    return panelRect(m_look.edge, m_anchor.bar, m_anchor.work, m_anchor.x, m_anchor.y,
                     pixelsOf(**m_instance, "want-width", m_anchor.scale),
                     pixelsOf(**m_instance, "want-height", m_anchor.scale),
                     static_cast<std::int32_t>(std::lround(kGap * m_anchor.scale)));
}

void TrayPanel::hide()
{
    m_window->hide();
}

bool TrayPanel::shown() const noexcept
{
    return m_window->shown();
}

} // namespace rmw::barapp
