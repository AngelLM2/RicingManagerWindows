#include "rmw/domain/Parts.hpp"

#include "rmw/domain/CursorArt.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace rmw::domain
{
namespace
{

// The pointers take their colors from the look's accent: written down before the accent goes.
void settleCursorColors(Rice& rice)
{
    if (!rice.cursors || !rice.cursors->style)
    {
        return;
    }
    const CursorColors colors = cursorColorsOf(rice);
    rice.cursors->fill = ColorRef{colors.fill};
    rice.cursors->outline = ColorRef{colors.outline};
    rice.cursors->accent = ColorRef{colors.accent};
}

} // namespace

std::span<const LookPart> lookParts() noexcept
{
    static constexpr auto kParts = std::to_array<LookPart>({
        {"bar", ""},
        {"widgets", ""},
        {"pet", ""},
        {"island", ""},
        {"character", ""}, // the app's own face: on the Start button, in the island
        {"wallpaper", "wallpaper"},
        {"cursors", "cursors"},
        {"appearance", "appearance"},
        {"windows", ""},
        {"icons", "icons"},
        {"sounds", "sounds"},
        {"lockscreen", "lockscreen"},
    });
    return kParts;
}

const LookPart* findLookPart(std::string_view id) noexcept
{
    const auto parts = lookParts();
    const auto found = std::ranges::find(parts, id, &LookPart::id);
    return found == parts.end() ? nullptr : &*found;
}

bool hasPart(const Rice& rice, std::string_view part) noexcept
{
    return (part == "bar" && !rice.bars.empty()) || (part == "widgets" && !rice.widgets.empty()) ||
           (part == "pet" && rice.pet) || (part == "island" && rice.island) ||
           (part == "character" && (!rice.bars.empty() || rice.island)) ||
           (part == "wallpaper" && rice.wallpaper) || (part == "cursors" && rice.cursors) ||
           (part == "appearance" && rice.appearance) || (part == "windows" && rice.windows) ||
           (part == "icons" && rice.icons) || (part == "sounds" && rice.sounds) ||
           (part == "lockscreen" && rice.lockscreen);
}

Rice withoutParts(Rice rice, std::span<const std::string> parts)
{
    const auto off = [&](std::string_view part) { return std::ranges::find(parts, part) != parts.end(); };
    if (off("cursors"))
    {
        rice.cursors.reset();
    }
    if (off("appearance"))
    {
        settleCursorColors(rice);
        rice.appearance.reset();
    }
    if (off("bar"))
    {
        rice.bars.clear();
    }
    if (off("widgets"))
    {
        rice.widgets.clear();
    }
    if (off("pet"))
    {
        rice.pet.reset();
    }
    if (off("island"))
    {
        rice.island.reset();
    }
    if (off("wallpaper"))
    {
        rice.wallpaper.reset();
    }
    if (off("windows"))
    {
        rice.windows.reset();
    }
    if (off("icons"))
    {
        rice.icons.reset();
    }
    if (off("sounds"))
    {
        rice.sounds.reset();
    }
    if (off("lockscreen"))
    {
        rice.lockscreen.reset();
    }
    return rice;
}

void takePart(Rice& into, const Rice& from, std::string_view part)
{
    if (part == "bar")
    {
        into.bars = from.bars;
    }
    else if (part == "widgets")
    {
        into.widgets = from.widgets;
    }
    else if (part == "pet")
    {
        into.pet = from.pet;
    }
    else if (part == "island")
    {
        into.island = from.island;
    }
    else if (part == "wallpaper")
    {
        into.wallpaper = from.wallpaper;
    }
    else if (part == "cursors")
    {
        into.cursors = from.cursors;
    }
    else if (part == "appearance")
    {
        into.appearance = from.appearance;
    }
    else if (part == "windows")
    {
        into.windows = from.windows;
    }
    else if (part == "icons")
    {
        into.icons = from.icons;
    }
    else if (part == "sounds")
    {
        into.sounds = from.sounds;
    }
    else if (part == "lockscreen")
    {
        into.lockscreen = from.lockscreen;
    }
}

Rice onlyPart(const Rice& rice, std::string_view part)
{
    Rice whole = rice;
    settleCursorColors(whole);
    Rice one;
    one.schema = whole.schema;
    one.meta = whole.meta;
    one.palette = whole.palette;
    takePart(one, whole, part);
    return one;
}

} // namespace rmw::domain
