#pragma once

#include "rmw/domain/Rice.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

// The Slint source of one bar, generated from its zones (ADR-0008: widgets are .slint components
// composed into a generated root and compiled by the interpreter). Each item becomes a "slot" with
// its own properties and callbacks on the root — "w3-text", "w3-clicked" — so two clocks with
// different formats never share state, and providers address an item by its prefix.
namespace rmw::bar
{

struct WidgetProperty
{
    std::string_view name; // in the widget component
    std::string_view type; // Slint type: "string", "bool", "[WindowItem]"...
};

// A widget the bar can show: built-ins now, plugin widgets later (docs/12). Every widget
// component also takes `foreground: color` and `vertical: bool` from the bar.
struct WidgetKind
{
    std::string_view id;        // as written in the rice: "clock"
    std::string_view component; // the component in the widget sources: "RmwClock"
    std::span<const WidgetProperty> properties;
    std::span<const std::string_view> callbacks; // "clicked", or with argument types: "activate(int)"
    // Another component for vertical bars (a list laid out top to bottom); empty = the same.
    // NOLINTNEXTLINE(readability-redundant-member-init): lets a kind leave it out
    std::string_view verticalComponent = {};
    // Whether the component declares `foreground` and `vertical` (built-ins do; a plugin's may not).
    bool takesForeground = true;
    bool takesVertical = true;
    // Whether it declares `item-radius` (its highlights follow the bar's corners) and `accent`
    // (Windows' accent color, for what is active). Built-ins do; a plugin's widget may.
    bool takesItemRadius = false;
    bool takesAccent = false;
    // Whether it declares `on` (what is read over the accent) and `size` (an icon's tile). Built-ins do.
    bool takesTile = false;
};

struct Slot
{
    std::string prefix; // "w3"
    const domain::BarItem* item = nullptr;
    const WidgetKind* kind = nullptr;
    std::size_t zone = 0;  // of the bar's: 0 left, 1 center, 2 right
    std::size_t index = 0; // among the zone's items, the unknown ones too
};

struct GeneratedBar
{
    std::string source;               // widget sources + the generated root component "Bar"
    std::vector<Slot> slots;          // in zone order: left, center, right
    std::vector<std::string> unknown; // item ids no widget handles (left out)
};

// `widgetSources` defines every component and struct the kinds refer to. The root has properties
// "bar-background" (brush), "bar-radius" (length), "bar-foreground", "bar-accent" and "bar-on" (colors) and
// "bar-matte" (the window background the bar's renderer switches between black and white).
[[nodiscard]] GeneratedBar generateBarSource(const domain::BarConfig& bar, std::span<const WidgetKind> kinds,
                                             std::string_view widgetSources);

// The panel a plugin's widget opens: the root component "PluginPanel" around `kind`, `width` wide (logical px),
// as tall as what it holds up to "room", scrolled past that. Its properties and callbacks are the kind's with
// "p-" in front; "tint", "foreground", "accent", "on", "radius", "want-width", "want-height", "listen",
// "dismiss" and "resized" are as in our own panels.
[[nodiscard]] std::string generatePanelSource(const WidgetKind& kind, int width, std::string_view widgetSources);

// `source` without the components, structs and globals of ours ("Rmw...") that nothing in it comes to: what
// Slint compiles for a bar is held for as long as the process lives.
[[nodiscard]] std::string onlyUsed(std::string_view source);

} // namespace rmw::bar
