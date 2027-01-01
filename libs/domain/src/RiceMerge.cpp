#include "rmw/domain/RiceMerge.hpp"

#include "rmw/domain/RiceWriter.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace rmw::domain
{
namespace
{

// What the file would say: the same text, the same thing.
std::string textOf(const Rice& rice)
{
    return writeRice(rice);
}
std::string textOf(const DeskWidget& widget)
{
    Rice alone;
    alone.widgets.push_back(widget);
    return writeRice(alone);
}
std::string textOf(const BarConfig& bar)
{
    Rice alone;
    alone.bars.push_back(bar);
    return writeRice(alone);
}

// `copy(to, from)` takes one part of the whole: theirs goes into `out` where ours is still the base's.
template <class Whole, class Copy>
void take(const Whole& base, const Whole& ours, const Whole& theirs, Whole& out, const Copy& copy)
{
    Whole probe = base;
    copy(probe, ours);
    if (textOf(probe) == textOf(base))
    {
        copy(out, theirs);
    }
}

template <class Whole, class Part>
auto member(Part Whole::* part)
{
    return [part](Whole& to, const Whole& from) { to.*part = from.*part; };
}

DeskWidget merged(const DeskWidget& base, const DeskWidget& ours, const DeskWidget& theirs)
{
    DeskWidget out = ours;
    take(base, ours, theirs, out, [](DeskWidget& to, const DeskWidget& from) {
        to.monitor = from.monitor;
        to.anchor = from.anchor;
        to.x = from.x;
        to.y = from.y;
    });
    take(base, ours, theirs, out, [](DeskWidget& to, const DeskWidget& from) {
        to.size = from.size;
        to.width = from.width;
        to.height = from.height;
    });
    take(base, ours, theirs, out, [](DeskWidget& to, const DeskWidget& from) {
        to.style = from.style;
        to.tint = from.tint;
        to.foreground = from.foreground;
        to.accent = from.accent;
    });
    take(base, ours, theirs, out, member(&DeskWidget::settings));
    return out;
}

BarConfig merged(const BarConfig& base, const BarConfig& ours, const BarConfig& theirs)
{
    return textOf(base) == textOf(ours) ? theirs : ours;
}

bool sameKind(const DeskWidget& a, const DeskWidget& b)
{
    return a.kind == b.kind;
}
bool sameKind(const BarConfig&, const BarConfig&)
{
    return true;
}

// The ones of a list, one by one; whole when they are not the same ones anymore.
template <class One>
void takeEach(const Rice& base, const Rice& ours, const Rice& theirs, Rice& out,
              std::vector<One> Rice::* list)
{
    const auto alike = [&](const std::vector<One>& a, const std::vector<One>& b) {
        return std::ranges::equal(a, b, [](const One& x, const One& y) { return sameKind(x, y); });
    };
    if (!alike(base.*list, ours.*list) || !alike(base.*list, theirs.*list))
    {
        take(base, ours, theirs, out, member(list));
        return;
    }
    for (std::size_t i = 0; i < (out.*list).size(); ++i)
    {
        (out.*list)[i] = merged((base.*list)[i], (ours.*list)[i], (theirs.*list)[i]);
    }
}

} // namespace

Rice mergedRice(const Rice& base, const Rice& ours, const Rice& theirs)
{
    Rice out = ours;
    const auto part = [&](auto which) { take(base, ours, theirs, out, member(which)); };
    part(&Rice::meta);
    part(&Rice::palette);
    part(&Rice::appearance);
    part(&Rice::wallpaper);
    part(&Rice::cursors);
    part(&Rice::sounds);
    part(&Rice::icons);
    part(&Rice::lockscreen);
    part(&Rice::windows);
    part(&Rice::taskbar);
    part(&Rice::start);
    takeEach(base, ours, theirs, out, &Rice::bars);
    takeEach(base, ours, theirs, out, &Rice::widgets);
    part(&Rice::pet);
    part(&Rice::island);
    part(&Rice::none);
    part(&Rice::pluginRequirements);
    part(&Rice::pluginSettings);
    return out;
}

} // namespace rmw::domain
