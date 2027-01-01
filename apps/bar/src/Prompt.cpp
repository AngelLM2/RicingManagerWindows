#include "Prompt.hpp"

#include "EmbeddedUi.hpp"
#include "Glass.hpp"
#include "Widgets.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr double kGap = 10.0;

Value text(std::string_view words)
{
    return Value(slint::SharedString(words));
}

} // namespace

Prompt& Prompt::instance()
{
    static Prompt prompt;
    return prompt;
}

bool Prompt::ensure()
{
    if (m_instance)
    {
        return true;
    }
    Menu made = makeMenu(std::string(uiSource("prompt")), "prompt");
    if (made.window == nullptr)
    {
        return false;
    }
    m_instance = std::move(made.instance);
    m_window = made.window;
    (*m_instance)->set_callback("accepted", [this](std::span<const Value>) {
        accepted();
        return Value();
    });
    (*m_instance)->set_callback("chosen", [this](std::span<const Value> arguments) {
        const auto which = arguments.empty() ? std::nullopt : arguments[0].to_number();
        if (which && m_ask.choose)
        {
            m_ask.choose(static_cast<int>(*which));
        }
        return Value();
    });
    (*m_instance)->set_callback("dismiss", [this](std::span<const Value>) {
        m_window->hide();
        return Value();
    });
    (*m_instance)->show(); // prepared, not shown
    return true;
}

void Prompt::open(const PanelLook& look, const PanelAnchor& anchor, Ask ask, const void* owner)
{
    if (!ensure())
    {
        return;
    }
    m_look = look;
    m_near = anchor;
    m_ask = std::move(ask);
    m_owner = owner;
    auto& instance = *m_instance;
    const double radius = 16.0;
    wear(*instance, look, radius);
    const domain::Color on = inkOver({look.accent.red(), look.accent.green(), look.accent.blue(), 255});
    instance->set_property("on", Value(slint::Brush(slint::Color::from_rgb_uint8(on.r, on.g, on.b))));
    instance->set_property("heading", text(m_ask.heading));
    instance->set_property("sign", text(m_ask.icon));
    instance->set_property("save",
                           text(m_ask.save.empty() ? (portuguese() ? "Salvar" : "Save") : m_ask.save));
    instance->set_property("label-1", text(m_ask.label1));
    instance->set_property("label-2", text(m_ask.label2));
    instance->set_property("placeholder-1", text(m_ask.placeholder1));
    instance->set_property("placeholder-2", text(m_ask.placeholder2));
    instance->set_property("value-1", text(m_ask.value1));
    instance->set_property("value-2", text(m_ask.value2));
    instance->set_property("note", text(""));
    instance->set_property("choices", Value(std::shared_ptr<slint::Model<Value>>(
                                          std::make_shared<slint::VectorModel<Value>>())));
    m_window->settle();
    MenuPlace place;
    place.scale = anchor.scale;
    place.radius = radius;
    place.from = look.edge;
    place.rect =
        panelRect(look.edge, anchor.bar, anchor.work, (anchor.bar.left + anchor.bar.right) / 2,
                  (anchor.bar.top + anchor.bar.bottom) / 2, pixelsOf(*instance, "want-width", anchor.scale),
                  pixelsOf(*instance, "want-height", anchor.scale),
                  static_cast<std::int32_t>(std::lround(kGap * anchor.scale)));
    m_window->showAt(place);
    instance->invoke("start", {});
}

void Prompt::refit()
{
    if (m_window == nullptr || !m_window->shown())
    {
        return;
    }
    m_window->settle();
    m_window->moveTo(panelRect(m_look.edge, m_near.bar, m_near.work, (m_near.bar.left + m_near.bar.right) / 2,
                               (m_near.bar.top + m_near.bar.bottom) / 2,
                               pixelsOf(**m_instance, "want-width", m_near.scale),
                               pixelsOf(**m_instance, "want-height", m_near.scale),
                               static_cast<std::int32_t>(std::lround(kGap * m_near.scale))));
}

void Prompt::offer(const std::vector<std::string>& choices)
{
    if (!m_instance)
    {
        return;
    }
    auto model = std::make_shared<slint::VectorModel<Value>>();
    for (const auto& choice : choices)
    {
        model->push_back(text(choice));
    }
    (*m_instance)->set_property("choices", Value(std::shared_ptr<slint::Model<Value>>(model)));
    (*m_instance)->set_property("note", text(""));
    refit();
}

void Prompt::accepted()
{
    const auto value = [this](const char* property) {
        const auto got = (*m_instance)->get_property(property);
        const auto words = got ? got->to_string() : std::nullopt;
        std::string out = words ? std::string(*words) : std::string();
        out.erase(0, std::min(out.find_first_not_of(" \t"), out.size()));
        out.erase(out.find_last_not_of(" \t") + 1);
        return out;
    };
    if (m_ask.accept)
    {
        finish(m_ask.accept(value("value-1"), value("value-2")));
    }
}

void Prompt::finish(const std::string& problem)
{
    if (!m_instance)
    {
        return;
    }
    if (problem.empty())
    {
        m_window->hide();
        return;
    }
    const bool waiting = problem == kWait;
    (*m_instance)->set_property("trouble", Value(!waiting));
    (*m_instance)
        ->set_property("note", text(waiting ? (portuguese() ? "Procurando..." : "Looking...") : problem));
    refit();
}

void Prompt::forget(const void* owner)
{
    if (owner == m_owner)
    {
        m_ask = {};
        m_owner = nullptr;
        if (m_window != nullptr)
        {
            m_window->hide();
        }
    }
}

void Prompt::shutdown()
{
    m_ask = {};
    if (m_instance)
    {
        (*m_instance)->hide();
    }
    m_instance.reset();
    m_window = nullptr;
}

} // namespace rmw::barapp
