#pragma once

#include "rmw/bar/Source.hpp"

#include <span>
#include <string_view>

namespace rmw::barapp
{

// The widgets built into the bar (docs/04 M3): what each one is called in a rice, and its component in
// apps/bar/ui/widgets.slint.
[[nodiscard]] std::span<const bar::WidgetKind> builtinKinds() noexcept;
// That file with its icons inside, as the build embedded it.
[[nodiscard]] std::string_view builtinSources() noexcept;

} // namespace rmw::barapp
