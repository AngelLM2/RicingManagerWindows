#pragma once

#include "rmw/domain/Rice.hpp"

namespace rmw::domain
{

// A rice changed in two places at once (the settings window has it open, and a widget is dragged on the
// screen): `ours`, with what only `theirs` changed since `base`, which both began from. Part by part
// ([theme], [cursors]...); the widgets and the bars, while they are the same ones, one by one, and of a
// widget its place, its look and its own settings apart. What both changed is as `ours` has it.
[[nodiscard]] Rice mergedRice(const Rice& base, const Rice& ours, const Rice& theirs);

} // namespace rmw::domain
