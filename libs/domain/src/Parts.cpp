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

Rice onlyPart(const Rice& rice, std::string_view part)
{
    Rice whole = rice;
    settleCursorColors(whole);
    Rice one;
    one.schema = whole.schema;
    one.meta = whole.meta;
    one.palette = whole.palette;
    if (part == "bar")
    {
        one.bars = std::move(whole.bars);
    }
    else if (part == "widgets")
    {
        one.widgets = std::move(whole.widgets);
    }
    else if (part == "pet")
    {
        one.pet = std::move(whole.pet);
    }
    else if (part == "island")
    {
        one.island = std::move(whole.island);
    }
    else if (part == "wallpaper")
    {
        one.wallpaper = std::move(whole.wallpaper);
    }
    else if (part == "cursors")
    {
        one.cursors = std::move(whole.cursors);
    }
    else if (part == "appearance")
    {
        one.appearance = std::move(whole.appearance);
    }
    else if (part == "windows")
    {
        one.windows = std::move(whole.windows);
    }
    else if (part == "icons")
    {
        one.icons = std::move(whole.icons);
    }
    else if (part == "sounds")
    {
        one.sounds = std::move(whole.sounds);
    }
    else if (part == "lockscreen")
    {
        one.lockscreen = std::move(whole.lockscreen);
    }
    return one;
}

} // namespace rmw::domain
