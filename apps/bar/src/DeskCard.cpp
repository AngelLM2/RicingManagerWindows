#include "DeskCard.hpp"

#include "EmbeddedUi.hpp"
#include "Glass.hpp"

#include "rmw/base/Log.hpp"

#include <string_view>
#include <utility>
#include <variant>

namespace rmw::barapp
{
namespace
{

using slint::interpreter::Value;

constexpr double kGlassTint = 0.5; // of the tint over the glass

Value brushOf(const domain::Color& color)
{
    return Value(slint::Brush(slint::Color::from_rgb_uint8(color.r, color.g, color.b)));
}

std::optional<domain::Color> colorIn(const std::optional<domain::ColorRef>& ref)
{
    const auto* color = ref ? std::get_if<domain::Color>(&ref->value) : nullptr;
    return color != nullptr ? std::optional(*color) : std::nullopt;
}

int sizeNumber(domain::DeskSize size) noexcept
{
    return size == domain::DeskSize::Small ? 0 : size == domain::DeskSize::Medium ? 1 : 2;
}

} // namespace

std::shared_ptr<const slint::interpreter::ComponentDefinition> deskDefinition()
{
    static std::weak_ptr<const slint::interpreter::ComponentDefinition> made;
    if (auto there = made.lock())
    {
        return there;
    }
    slint::interpreter::ComponentCompiler compiler;
    auto definition = compiler.build_from_source(uiSource("desk"), "desk.slint");
    for (const auto& diagnostic : compiler.diagnostics())
    {
        if (diagnostic.level == slint::interpreter::DiagnosticLevel::Error)
        {
            log::error("desk: line {}: {}", diagnostic.line, std::string_view(diagnostic.message));
        }
    }
    if (!definition)
    {
        return nullptr;
    }
    auto fresh = std::make_shared<const slint::interpreter::ComponentDefinition>(std::move(*definition));
    made = fresh;
    return fresh;
}

CardColors cardColors(const domain::DeskWidget& widget, const domain::Color& behind,
                      const std::optional<domain::Color>& accent, double scale)
{
    CardColors out;
    const bool light = luminanceOf(behind) > 0.42;
    out.tint = colorIn(widget.tint)
                   .value_or(light ? blend(behind, {255, 255, 255, 255}, 0.72)
                                   : blend(behind, {8, 8, 16, 255}, 0.66));
    if (const auto material = materialOf(widget.style))
    {
        const Finish finish{*material, out.tint, *material == Material::Crystal ? kCrystalShare : kGlassTint,
                            kCardRadius * scale, scale};
        out.finish = readable(finish, behind, colorIn(widget.foreground).value_or(inkOver(behind)));
    }
    out.ground = out.finish ? groundOf(*out.finish, behind) : behind;
    out.ink = colorIn(widget.foreground).value_or(inkOver(out.ground));
    if (contrastOf(out.ink, out.ground) < 3.0)
    {
        out.ink = inkOver(out.ground); // the rice's own would not be read here
    }
    out.accent = colorIn(widget.accent).value_or(accent.value_or(domain::Color{0x60, 0xCD, 0xFF, 255}));
    const domain::Color away =
        luminanceOf(out.ground) > 0.4 ? domain::Color{0, 0, 0, 255} : domain::Color{255, 255, 255, 255};
    for (int step = 0; step < 6 && contrastOf(out.accent, out.ground) < 2.0; ++step)
    {
        out.accent = blend(out.accent, away, 0.16);
    }
    out.on = inkOver(out.accent);
    return out;
}

void setKind(const Instance& card, const domain::DeskWidget& widget)
{
    card->set_property("kind", Value(slint::SharedString(widget.kind)));
    card->set_property("size", Value(static_cast<double>(sizeNumber(widget.size))));
    card->set_property("clear", Value(widget.style == domain::DeskStyle::Clear));
    card->set_property("radius", Value(kCardRadius));
}

void setColors(const Instance& card, const CardColors& colors)
{
    card->set_property("tint", brushOf(colors.ground));
    card->set_property("ink", brushOf(colors.ink));
    card->set_property("accent", brushOf(colors.accent));
    card->set_property("on", brushOf(colors.on));
}

} // namespace rmw::barapp
