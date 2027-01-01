#pragma once

#include "rmw/domain/Value.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The names rmw-plugin-host knows the plugins' widgets by. A bar that changes (a drag, a setting, another look,
// the scale) is made again beside the one it replaces: its widgets take over the names of the ones that were
// there, so for the host nothing went away, and they go on showing what they showed.
namespace rmw::bar
{

struct PluginKey
{
    std::string key; // "<bar>/<slot>" of the bar it was first made for
    std::string plugin;
    domain::Value config;
    std::size_t bar = 0; // the number of the bar it is on now
};

class PluginKeys
{
public:
    // What was on the screen before the bars change.
    explicit PluginKeys(std::vector<PluginKey> before)
        : m_free(std::move(before))
    {
    }

    // That bar stays as it is: its names stay its own.
    void keep(std::size_t bar);
    // The name of a widget of `plugin` on a new bar that takes the place of `replaced`: of the same plugin
    // there with the same settings; else there; else anywhere with the same settings; else anywhere. Each one
    // once. `fresh` when there is none.
    [[nodiscard]] std::string take(std::string_view plugin, const domain::Value& config, std::size_t replaced,
                                   std::string fresh);

private:
    std::vector<PluginKey> m_free;
};

} // namespace rmw::bar
