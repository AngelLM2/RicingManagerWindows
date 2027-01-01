#pragma once

#include "BarPanel.hpp"
#include "PluginWidgets.hpp"

#include "rmw/domain/Value.hpp"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace rmw::barapp
{

// The panel a plugin's widget opens beside it ([panel] in plugin.toml): the plugin's drawing, checked like its
// widget, in a window of ours — one for all plugins, in the bar's colors, closed like any of our panels. What
// it shows comes from the plugin host while it is open, and is forgotten when it closes.
class PluginPanel final : public BarPanel
{
public:
    static PluginPanel& instance();

    struct Answers
    {
        std::function<void(const std::string& key, const std::string& callback, domain::Value::Array)> clicked;
        std::function<void(const std::string& key)> closed;
    };

    // For the widget `key` of `bar` (`barWindow`: HWND). One that was open for another goes first. False: it
    // cannot be drawn (the log says why).
    [[nodiscard]] bool open(const std::string& key, const PluginWidget& widget, PluginWidgets& widgets,
                            const BuiltUi& bar, void* barWindow, const domain::Value::Table& values,
                            Answers answers);
    void update(std::string_view key, const domain::Value::Table& values);
    void close(std::string_view key);
    // The plugins are read again: nothing of them stays.
    void forget();

private:
    PluginPanel()
        : BarPanel("plugin")
    {
    }
    ~PluginPanel() = default;

    [[nodiscard]] Menu make() override;
    void made() override;
    void opening() override;
    [[nodiscard]] bool ready() const override { return true; }
    void turned(std::string_view) override {}
    void closed() override;
    void forgotten() override { m_rows.clear(); }
    void apply(const domain::Value::Table& values);

    PluginWidgets* m_widgets = nullptr;
    std::unique_ptr<PluginWidget> m_panel; // what is drawn
    std::string m_plugin;                  // whose it is
    std::string m_key;                     // the widget it is open for
    domain::Value::Table m_first;          // what it opens with
    std::map<std::string, PluginRows, std::less<>> m_rows;
    Answers m_answers;
    // Slint never gives back what it compiled: the same one again is the one there was.
    std::map<std::string, slint::interpreter::ComponentDefinition, std::less<>> m_definitions;
};

} // namespace rmw::barapp
