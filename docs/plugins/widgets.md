# Bar widgets (`.slint`)

> [Português](../pt-BR/plugins/widgets.md)

A plugin widget is a [Slint](https://slint.dev) component, the same language the bar is written in. The bar **compiles** the plugin's `.slint` inside itself (not the Luau code, which stays in `rmw-plugin-host`), so the file goes through a validator first: what enters the bar is only **interface**, never access to files or windows.

## The contract

```toml
# plugin.toml
[widget]
ui        = "widget.slint"
component = "Cpu"

[widget.properties]
text = "string"
load = "float"

[widget.callbacks]
clicked = []
```

```slint
// widget.slint
export component Cpu inherits Rectangle {
    in property <color> foreground;   // from the bar: the rice's text color
    in property <bool> vertical;      // from the bar: true on a vertical bar
    in property <string> text: "…";   // from the script (w:set), with a first value
    in property <float> load;
    callback clicked();
    min-width: 72px;
    Text {
        text: root.text;
        color: root.foreground;
        vertical-alignment: center;
    }
    TouchArea {
        clicked => { root.clicked(); }
    }
}
```

- Write the component named in `component` as an `export component`. It must declare each property of the manifest as an `in property` (or `in-out`), and each callback. The bar checks this when it loads the widget; `mira plugin validate` checks it for `component`.
- `foreground` and `vertical` are optional: declare them to get them from the bar. `mira plugin validate` warns when they are missing.
- Two more come from the bar (API 1.1): `in property <length> item-radius` (the radius of highlights: it follows the bar's corners) and `in property <color> accent` (Windows' accent color, the one the rice applies). A hover highlight that matches the bar:
  `background: touch.has-hover ? root.foreground.transparentize(89%) : transparent; border-radius: root.item-radius; animate background { duration: 120ms; }`. If your manifest already has a property `accent` or `item-radius` (set by the script), the bar does not overwrite it.
- Give properties a first value (`: "…"`): the bar shows the widget before the script answers.
- The widget gets the bar's height (or its width, on a vertical bar); ask for width with `min-width`/`preferred-width`. To disappear, use `visible: false` and width 0 (see `now-playing`).
- `vertical_component` (optional) is used on vertical bars: a side bar is about 48 px wide, and a wide widget is cut there. It must declare the same properties and callbacks.
- What does not show (width 0, or height 0 on a side bar) leaves no empty space between its neighbors.
- A right click that the widget answers (a callback when the button is **released**) does not open the bar's menu.
- Lists change **in place**: a row that is still there is not rebuilt, and a click in progress is not lost.

## The panel

```toml
[panel]
ui        = "panel.slint"
component = "List"
width     = 320            # 160 to 480 (default 300); the height is that of the content

[panel.properties]
title = "string"

[panel.callbacks]
pick = ["int"]
```

The component follows the same rules, and the same validator, as the widget. The bar gives it `foreground`, `accent` and `on` (what is read over the `accent`), if it declares them. The window, the background, the corners, the 14 px margin, the scrolling and Esc belong to the bar. It needs `[widget]` and `[entry]`. The script side is in [api.md](api.md#panel-panel). Examples: `clipboard`, `volume-mixer` and `weather`.

`mira plugin validate` does not check the panel's `.slint`: the bar does, when the panel opens. Open it once under `mira plugin dev` and read the log.

## Types

| Manifest | Slint | In Luau (`w:set`) |
|---|---|---|
| `string` | `string` | text (up to 4 KB) |
| `int` | `int` | integer |
| `float` | `float` | number |
| `length` | `length` | number (logical pixels) |
| `bool` | `bool` | `true`/`false` |
| `color` | `color` | `"#RRGGBB"` or `"#RRGGBBAA"` |
| `image` | `image` | `""` (none), a path **in the plugin's folder** (`"icons/sun.svg"`, png/jpg/svg), `"window:<id>"` (the icon of a window of `windows.list`) or `"tray:<id>"` (an icon of `tray`). The last two need the permission of their provider |
| `Name` (struct) | `export struct Name { ... }` with the same fields | table `{ field = value }` |
| `[T]` | `[T]` | list (up to 256 items) |

The structs of the manifest (`[widget.structs.Name]`) and of the `.slint` must have the same fields and types. See [`window-list`](../../tests/plugins/window-list) (`[Entry]` with an `image`).

Callbacks carry up to 4 arguments of type `string`, `int`, `float` or `bool`, which reach Luau in the same order: `callback pick(int);` ↔ `pick = ["int"]` ↔ `w:on("pick", function(id) ... end)`.

## What the validator allows

All of the Slint language **except**:

| Refused | Why |
|---|---|
| `import` of files; only `import { Button, ... } from "std-widgets.slint";`. Re-exports too | files and fonts stay out; Slint's standard widgets are available |
| `@image-url` with anything but one plain relative path, or outside the folder | images come only from the plugin's folder (up to 32 per file); `..`, absolute paths and links that leave the folder are refused |
| other `@` words than `@image-url`, `@linear-gradient`, `@radial-gradient`, `@conic-gradient`, `@children` and `@tr` | |
| `Timer` | the host sets the pace (≥ 250 ms between updates) |
| `Window`, `PopupWindow`, `Dialog`, `ContextMenu`, `ContextMenuArea`, `Menu`, `MenuBar`, `MenuItem`, `MenuSeparator` | the bar is the only window |
| `iteration-count` | an endless animation makes the bar redraw forever |
| `for x in` anything but a plain number up to 256 or a list property (`for item in root.items`); repeaters inside repeaters that make more than 4096 elements (a list counts as 256) | an expression could make millions of elements |
| strings, `@` and braces inside a `\{ }` in a text | |
| names starting with `Rmw` (in any case) | they belong to the bar |
| files over 64 KB, 20,000 tokens, 32 levels of nesting, texts over 4 KB | |

Animations with a duration (`animate width { duration: 150ms; }`) and states work. Fonts: those installed in Windows, by name. For icons use `font-family: "Segoe MDL2 Assets"`: it exists in Windows 10 and 11 ("Segoe Fluent Icons" is only in 11).

Top-level names (`Chip`, `Entry`...) are renamed internally, so two plugins can each have a `Chip`. Error messages use the names of your file, with the line.

## Development

```powershell
mira plugin dev C:\code\my-widget
```

Saving the `.slint`, the `.luau` or the `plugin.toml` reloads the widget in less than 1 s, without restarting the bar. `mira plugin dev` shows the plugin's lines of the host's log and of the bar's.

Errors in the `.slint` show up in two steps:

1. **The validator** (also in `mira plugin validate`): what is refused above, and whether the component declares the properties and callbacks of the manifest: `widget.slint:12: 'Timer' is not allowed in a plugin widget`.
2. **The Slint compiler**, inside the bar (the CLI does not have Slint): syntax errors, names that do not exist, types that do not match `plugin.toml`. The bar tries each widget alone, leaves out only the one that failed and logs the line of **your** file:
   `bar: plugin widget io.github.you.my-widget: widget.slint:7:18: <Slint's message>`. A type that does not match the manifest shows as `does not fit plugin.toml: ...`.

In both cases the rest of the bar still shows.
