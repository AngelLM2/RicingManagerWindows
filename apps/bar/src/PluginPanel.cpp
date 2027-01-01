#include "PluginPanel.hpp"

#include "Widgets.hpp"

#include "rmw/bar/Source.hpp"
#include "rmw/base/Log.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace rmw::barapp
{

PluginPanel& PluginPanel::instance()
{
    static PluginPanel panel;
    return panel;
}

bool PluginPanel::open(const std::string& key, const PluginWidget& widget, PluginWidgets& widgets,
                       const BuiltUi& bar, void* barWindow, const domain::Value::Table& values, Answers answers)
{
    if (!m_panel || m_plugin != widget.id)
    {
        auto panel = widgets.panelOf(widget);
        if (!panel)
        {
            log::error("bar: the panel of {} left out: {}", widget.id, panel.error().message());
            return false;
        }
        forget(); // another plugin's drawing
        m_panel = std::move(*panel);
        m_plugin = widget.id;
    }
    m_widgets = &widgets;
    if (shown() && m_key != key)
    {
        hide(); // the same plugin, on another bar: whoever had it open hears so
    }
    m_key = key;
    m_answers = std::move(answers);
    m_first = values;
    // Open already, or closed by this very click: the click meant "close".
    return toggle(bar, barWindow, key) && shown();
}

Menu PluginPanel::make()
{
    const std::string source =
        bar::generatePanelSource(m_panel->kind, m_panel->manifest.width, PluginWidgets::sourcesWith(*m_panel, {}));
    auto known = m_definitions.find(source);
    if (known == m_definitions.end())
    {
        slint::interpreter::ComponentCompiler compiler;
        auto definition = compiler.build_from_source(source, "panel.slint");
        if (!definition)
        {
            const std::size_t before = PluginWidgets::lineBefore(source, m_panel->id);
            for (const auto& diagnostic : compiler.diagnostics())
            {
                log::error("bar: the panel of {}: {}:{}: {}", m_panel->id, m_panel->manifest.ui,
                           diagnostic.line > before ? diagnostic.line - before : diagnostic.line,
                           std::string_view(diagnostic.message));
            }
            return {};
        }
        known = m_definitions.emplace(source, std::move(*definition)).first;
    }
    Menu menu = makeMenu([&] { return interpretedUi(known->second.create()); });
    if (menu.window != nullptr)
    {
        useBarFont(menu.instance->window());
    }
    return menu;
}

void PluginPanel::made()
{
    for (const auto& callback : m_panel->manifest.callbacks)
    {
        answers(std::format("p-{}", callback.name).c_str(),
                [this, name = callback.name](std::span<const Value> arguments) {
                    if (m_answers.clicked)
                    {
                        m_answers.clicked(m_key, name, valuesOf(arguments));
                    }
                });
    }
}

void PluginPanel::opening()
{
    apply(m_first);
    m_first.clear();
}

void PluginPanel::closed()
{
    // Nothing of what it showed is kept (it may be what the person copied).
    for (auto& [name, rows] : m_rows)
    {
        rows.shown.clear();
        rows.model->clear();
    }
    if (m_answers.closed)
    {
        m_answers.closed(m_key);
    }
}

void PluginPanel::update(std::string_view key, const domain::Value::Table& values)
{
    if (shown() && m_key == key)
    {
        apply(values);
    }
}

void PluginPanel::close(std::string_view key)
{
    if (shown() && m_key == key)
    {
        hide();
    }
}

void PluginPanel::forget()
{
    shutdown();
    m_rows.clear();
    m_panel.reset();
    m_plugin.clear();
}

void PluginPanel::apply(const domain::Value::Table& values)
{
    m_widgets->apply(ui(), *m_panel, "p", values, m_rows);
    rowsChanged();
}

} // namespace rmw::barapp
