# `plugin.toml` reference

> [Português](../pt-BR/plugins/manifesto.md)

A plugin is a folder with a `plugin.toml` at its root. Installing, `mira plugin validate` and `mira plugin dev` read it with the same rules: unknown keys are errors, so a typo never passes silently, and each message names the path (`widget.properties.title`) and what was expected.

```toml
schema = 1                                   # required, always 1 in this version

[plugin]
id          = "io.github.you.now-playing"    # reverse-DNS, unique, lower case
name        = "Now playing"
version     = "1.2.0"                        # semver
api         = "^1.0"                         # versions of the plugin API the plugin accepts
authors     = ["you"]                        # up to 16
license     = "MIT"                          # SPDX
homepage    = "https://github.com/you/now-playing"   # https only
description = "What is playing, with buttons."
kind        = ["bar.widget"]                 # 1 to 5 of: bar.widget, bar.skin, tweak, action, rule
min_app     = "0.4.0"                        # optional: oldest Mira it works with

[permissions]          # for scripts only; everything is shown at install
providers = ["media"]
actions   = ["media.control"]
network   = []         # domains (empty = no network)
storage   = false

[entry]
script = "main.luau"   # required for action and rule; optional for bar.widget

[widget]               # kind bar.widget
ui                 = "widget.slint"
component          = "NowPlaying"
vertical_component = "NowPlayingColumn"      # optional: used on a vertical bar

[widget.properties]
title = "string"

[widget.callbacks]
toggle = []

[config]               # schema of the settings
show_artist = { type = "bool", default = true, label = "Show the artist" }
```

## `[plugin]`

| Key | Required | Rules |
|---|---|---|
| `id` | yes | reverse-DNS (`io.github.you.name`): lower-case letters, digits, `-` and `.`; the same id names the widget in a `[[bar]]` |
| `name` | yes | short text, not empty |
| `version` | yes | semver (`1.2.0`, `0.3.0-beta.1`) |
| `api` | yes | semver requirement (`^1.0`, `>=1.0, <2.0`). If it does not accept this Mira's API (**1.2**), the plugin does not load and the message gives both versions |
| `kind` | yes | a text or a list; each kind needs its own table (below) |
| `authors`, `license`, `description` | no | texts; `description` may have several lines |
| `homepage` | no | `https://` |
| `category` | no | where Mira's window lists it: `time`, `system`, `media`, `windows`, `tools` or `creatures` |
| `preview` | no | a picture of it on the bar (a `.png`/`.jpg` in the folder), for its card in the window |
| `min_app` | no | oldest Mira version it works with |

Each `kind` needs its part, and a part without its `kind` is also an error:

| `kind` | Needs | Runs a script? |
|---|---|---|
| `bar.widget` | `[widget]` | optional (`[entry] script`) |
| `bar.skin` | `[skin]` | no |
| `tweak` | one or more `[[tweak]]` | no |
| `action` | one or more `[[action]]` and `[entry] script` | yes |
| `rule` | `[entry] script` | yes |

## `[permissions]`

What the script may **read** (`providers`), **do** (`actions`), **reach** (`network`) and **keep** (`storage`). Nothing is given unless it is listed here. The person sees the list at install, and an update that asks for **more** needs approval again. What each name gives is in [api.md](api.md#providers-read).

| Key | Values |
|---|---|
| `providers` | `time`, `system.cpu`, `system.memory`, `network.stats`, `battery`, `audio.volume`, **`audio.apps`**, **`clipboard`**, `monitors`, `virtual-desktops`, **`media`**, **`windows.list`**, **`tray`** |
| `actions` | `audio.app`, `clipboard.set`, `media.control`, `window.activate`, `window.focus`, `window.minimize`, **`window.close`**, `tray.click`, `rice.apply`, `rice.undo`, `wallpaper.next`, `launch.app`, `bar.toggle`, `bar.on`, `bar.off`, `appearance.toggle`, `appearance.dark`, `appearance.light` |
| `network` | up to 16 public domains: `"api.example.com"` or `"*.example.com"` (subdomains only). IP addresses, `localhost` and local names (`.local`, `.lan`, `.home`, `.internal`, `.test`...) are refused |
| `storage` | `true` to use `rmw.storage` (1 MB) |

**Bold** names are sensitive: highlighted at install, because they touch privacy or do something the person will feel. Network access is always highlighted.

A plugin that asks for `clipboard` may not ask for `network` or `storage` ([why](api.md#the-clipboard)).

## `[entry]`

| Key | Rules |
|---|---|
| `script` | relative path inside the folder, `.luau`, up to 256 KB |

## `[widget]`

| Key | Rules |
|---|---|
| `ui` | the `.slint` file (relative, inside the folder) |
| `component` | the exported component the bar shows (a capital letter, then letters and digits; up to 32 characters) |
| `vertical_component` | optional: the component for vertical bars; without it they use `component` |
| `[widget.structs.<Name>]` | up to 8 structs, each with 1 to 16 fields `field = "<type>"` |
| `[widget.properties]` | up to 32: `name = "<type>"` |
| `[widget.callbacks]` | up to 16: `name = ["<type>", ...]` (up to 4 arguments; `string`, `int`, `float` or `bool`) |

Types: `string`, `int`, `float`, `bool`, `color`, `image`, `length`, a declared struct (`"Entry"`), or a list of one of them (`"[Entry]"`, `"[string]"`). Struct fields take the simple types only.

Names of properties, callbacks and struct fields: lower-case letters, digits and `-`, starting with a letter, without `--` or a `-` at the end, up to 32 characters. A callback cannot have the name of a property. `foreground` and `vertical` come from the bar: declare them only in the `.slint` (see [widgets.md](widgets.md)).

The component must declare each property (`in property`) and each callback of the manifest; the bar checks this when it loads the widget.

## `[panel]`

What a click on the widget opens. The same keys as `[widget]` (without `vertical_component`; structs go in `[panel.structs.<Name>]`), plus `width`, from 160 to 480 (default 300). It needs `[widget]` and `[entry]`. See [widgets.md](widgets.md#the-panel).

## `[config]`

Each key is a setting with a schema; Mira's window builds the form from it. Up to 64 settings; names in `snake_case` (lower-case letters, digits and `_`, starting with a letter, up to 32 characters).

| `type` | Extra keys | `default` |
|---|---|---|
| `bool` | — | `true`/`false` (`false` if left out) |
| `int` | `min`, `max` | an integer in the range |
| `float` | `min`, `max` | a number in the range |
| `color` | — | required: `"#RRGGBB"`, `"#RRGGBBAA"` or `"palette.<name>"` |
| `choice` | `choices = [...]` (required, up to 32) | one of the `choices` (the first if left out) |
| `string` | `max_length` (in bytes; default and ceiling: 2048) | text |
| `place` | — | always empty: the person looks for the city by name, in the window |

A `place` reaches the script as `{ name = "Recife, Pernambuco, Brasil", latitude = -8.05, longitude = -34.9 }`, or as an empty table while nobody has chosen one.

All of them take `label`, `description` and `hidden = true` (it still works for the looks that set it, but the window does not show it). A `palette.<name>` color is resolved with the palette of the applied rice (`palette.accent` is the rice's accent, or Windows').

### Where the values come from

From weakest to strongest:

1. the `default` in the manifest;
2. the plugin's table in the rice: `[plugins."io.github.you.now-playing"]`;
3. the widget's table on the bar (widgets only): `right = [{ id = "io.github.you.now-playing", max_width = 300 }]`.

A value that does not fit (wrong type, out of range, not one of the choices) becomes a warning, and the value of the layer before it stays. The script reads the result in `rmw.config` (or `w.config`, per widget).

```toml
# rice.toml
[plugins]
requires = ["io.github.you.now-playing@^1.2"]

[plugins."io.github.you.now-playing"]
show_artist = false

[[bar]]
right = [{ id = "io.github.you.now-playing", max_width = 320 }, "clock"]
```

## `[skin]`: `kind = "bar.skin"`

The same keys as a rice's `[[bar]]`, at least one of: `position`, `mode`, `thickness`, `length`, `place`, `margin`, `radius`, `background`, `foreground`, `autohide`, `hide_native_taskbar`, `left`, `center`, `right`. A bar with `skin = "<id>"` starts from the skin; what the bar itself sets wins. Colors may be `palette.<name>`, resolved with the rice's palette.

```toml
[skin]
mode       = "float"
thickness  = 40
margin     = [8, 12]
radius     = 12
background = { kind = "acrylic", opacity = 0.6 }
```

```toml
# rice.toml
[plugins]
requires = ["io.github.you.island"]

[[bar]]
skin   = "io.github.you.island"
center = ["clock"]            # replaces the skin's center
```

## `[[tweak]]`: `kind = "tweak"`

See [tweaks.md](tweaks.md). Up to 64 per plugin; the same value cannot be set twice.

```toml
[[tweak]]
key   = 'HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced'
value = "HideFileExt"
type  = "dword"            # dword | string
data  = 0
restart_explorer = true    # optional: says that Explorer must restart to show all of it
```

## `[[action]]`: `kind = "action"`

Up to 32 actions. The script answers with `rmw.onaction("<name>", fn)`; callers use `<plugin id>:<name>`.

| Key | Rules |
|---|---|
| `name` | lower-case letters, digits and `-`, up to 32 characters; unique in the plugin |
| `label` | name shown in the interface (default: `name`) |
| `description` | text |

```toml
[[action]]
name  = "toggle"
label = "Focus mode"
```

```toml
# settings.toml
[[hotkey]]
keys   = "Ctrl+Alt+F"
action = "io.github.angellm2.focus-mode:toggle"
```

Hotkeys, rules and `mira action <id>:<action>` can call a plugin's action. It runs only while the plugin is on (in an applied rice, or with `mira plugin enable`).

## Files

- Every path is **relative** and stays **inside** the plugin's folder (`..`, absolute paths, `:` and names reserved by Windows are refused; so are links that leave the folder). Paths have up to 160 characters.
- Images: `.png`, `.jpg`, `.svg`; up to 2 MB and, for PNG and JPEG, 1024 px a side.
- Text in UTF-8 (with or without BOM). `plugin.toml` has up to 64 KB.
- An installed plugin has up to 1000 files and 64 MB, without links or junctions. A `.rmwp` holds only `.toml`, `.luau`, `.slint`, `.png`, `.jpg`, `.jpeg`, `.svg`, `.json`, `.md` and `.txt` files, and license notices.
