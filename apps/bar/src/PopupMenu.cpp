#include "PopupMenu.hpp"

#include "EmbeddedUi.hpp"

#include "rmw/base/Log.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr double kGap = 8.0; // from the bar, logical pixels

} // namespace

PopupMenu& PopupMenu::instance()
{
    static PopupMenu menu;
    return menu;
}

bool PopupMenu::ensure()
{
    if (m_instance)
    {
        return true;
    }
    Menu made = makeMenu(std::string(uiSource("popup")), "popup menu");
    if (made.window == nullptr)
    {
        return false;
    }
    m_instance = std::move(made.instance);
    m_window = made.window;
    (*m_instance)->set_callback("choose", [this](std::span<const Value> arguments) {
        const auto id = arguments.empty() ? std::nullopt : arguments[0].to_string();
        const auto chosen = std::exchange(m_chosen, {});
        m_window->hide();
        if (id && chosen)
        {
            // Not inside the click Slint is still handing out: what is chosen may take the bar apart.
            slint::invoke_from_event_loop([this, chosen, what = std::string(*id), owner = m_owner] {
                if (owner == m_owner)
                {
                    chosen(what);
                }
            });
        }
        return Value();
    });
    (*m_instance)->set_callback("dismiss", [this](std::span<const Value>) {
        m_window->hide();
        return Value();
    });
    (*m_instance)->show(); // prepared, not shown: MenuWindow shows it
    return true;
}

void PopupMenu::warmUp()
{
    static_cast<void>(ensure());
}

void PopupMenu::show(const slint::interpreter::ComponentInstance& bar, void* barWindow,
                     std::vector<PopupRow> rows, std::function<void(std::string_view id)> chosen,
                     const void* owner)
{
    show(lookOf(bar), anchorOf(barWindow), barWindow, std::move(rows), std::move(chosen), owner);
}

void PopupMenu::show(const PanelLook& look, const PanelAnchor& anchor, void* barWindow,
                     std::vector<PopupRow> rows, std::function<void(std::string_view id)> chosen,
                     const void* owner)
{
    if (anchor.bar.empty() || !ensure())
    {
        return;
    }
    m_chosen = std::move(chosen);
    m_owner = owner;
    auto model = std::make_shared<slint::VectorModel<Value>>();
    for (const PopupRow& row : std::as_const(rows))
    {
        model->push_back(Value(slint::interpreter::Struct{{"id", Value(slint::SharedString(row.id))},
                                                          {"label", Value(slint::SharedString(row.label))},
                                                          {"icon", Value(slint::SharedString(row.icon))},
                                                          {"checked", Value(row.checked)},
                                                          {"danger", Value(row.danger)},
                                                          {"heading", Value(row.heading)}}));
    }
    auto& instance = *m_instance;
    const double radius = std::clamp(look.radius, 10.0, 14.0);
    wear(*instance, look, radius);
    instance->set_property("current", Value(-1.0));
    instance->set_property("items", Value(std::shared_ptr<slint::Model<Value>>(model)));
    m_window->settle();
    MenuPlace place;
    place.rect = panelRect(look.edge, anchor.bar, anchor.work, anchor.x, anchor.y,
                           pixelsOf(*instance, "want-width", anchor.scale),
                           pixelsOf(*instance, "want-height", anchor.scale),
                           static_cast<std::int32_t>(std::lround(kGap * anchor.scale)));
    place.scale = anchor.scale;
    place.from = look.edge;
    place.radius = radius;
    m_window->showAt(place, barWindow);
    log::info("bar: a menu of {} rows at {},{} {}x{}", rows.size(), place.rect.left, place.rect.top,
              place.rect.width(), place.rect.height());
}

void PopupMenu::forget(const void* owner)
{
    if (owner == m_owner)
    {
        m_chosen = {};
        m_owner = this; // what was chosen and not told yet is dropped
        hide();
    }
}

void PopupMenu::hide()
{
    if (m_window != nullptr)
    {
        m_window->hide();
    }
}

void PopupMenu::shutdown()
{
    m_chosen = {};
    if (m_instance)
    {
        (*m_instance)->hide();
    }
    m_instance.reset();
    m_window = nullptr;
}

} // namespace rmw::barapp
