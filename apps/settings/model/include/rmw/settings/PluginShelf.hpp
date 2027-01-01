#pragma once

#include "rmw/domain/PluginManifest.hpp"
#include "rmw/domain/Rice.hpp"
#include "rmw/domain/Value.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What the plugins page does with a look: a plugin's widget on a bar and off it, its settings. No window.
namespace rmw::settings
{

// Why a plugin does not work, by what the core, the host or the bar wrote of it, as a key of Words.plugin-trouble:
// "slow", "memory", "drawing", "files", "version", "error"; "" for no reason.
[[nodiscard]] std::string_view pluginTrouble(std::string_view reason) noexcept;

// The bars of the look that show the widget (their places in it), what comes with a bar's style included.
[[nodiscard]] std::vector<std::size_t> barsWith(const domain::Rice& rice, std::string_view plugin);
// On that bar: before its clock when that is at the end, from where it can be dragged anywhere. The look asks for
// the plugin. False: there is no such bar, or no room.
bool putOnBar(domain::Rice& rice, std::string_view plugin, std::size_t bar);
// Off that bar; off the last one, the look does not ask for the plugin any more.
void takeOffBar(domain::Rice& rice, std::string_view plugin, std::size_t bar);

// What a field of a plugin's settings shows now: the look's value, or the plugin's own. What a bar's own item says
// wins, as it does on the bar.
[[nodiscard]] domain::Value pluginSetting(const domain::Rice& rice, std::string_view plugin,
                                          const domain::ConfigField& field);
[[nodiscard]] std::string settingText(const domain::Value& value);
// What was typed or chosen, as the field's value; nothing when it does not fit. Decimals with a comma, too.
[[nodiscard]] std::optional<domain::Value> settingFrom(const domain::ConfigField& field, std::string_view text);
// Written for the whole look (a bar's own item no longer says otherwise).
void setPluginSetting(domain::Rice& rice, std::string_view plugin, std::string_view key, domain::Value value);

} // namespace rmw::settings
