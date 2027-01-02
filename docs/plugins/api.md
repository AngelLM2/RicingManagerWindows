# The `rmw` API (Luau), version 1.2

> [Português](../pt-BR/plugins/api.md)

Scripts are [Luau](https://luau.org) (Roblox's typed Lua) running in `rmw-plugin-host`. Everything a plugin does goes through the global table `rmw`.

**New in 1.2:** the provider `study`.

**New in 1.1:** panels (`w.panel`), `rmw.off`, `rmw.allowed`, `rmw.settings`, `rmw.language`, the providers `audio.apps` and `clipboard`, the actions `audio.app` and `clipboard.set`. Ask for `api = "^1.1"` to use them; `^1.0` plugins keep working.

**Types.** The definitions are in [`plugins/template/rmw.d.luau`](../../plugins/template/rmw.d.luau). `mira plugin new` copies them to the plugin's folder with `.luaurc` (strict mode) and `.vscode/settings.json` for [luau-lsp](https://github.com/JohnnyMorganz/luau-lsp). Provider and action names are checked, so a typo is an error in the editor. Provider values arrive as `any`: name the type where you take them, as in `function(cpu: RmwCpu)`, `local battery: RmwBattery? = rmw.provider("battery")`, `w: RmwWidget`. The project's tests check every example against this file, in strict mode.

## The environment

- Luau libraries: `string`, `table`, `math`, `utf8`, `bit32`, `buffer`, `coroutine`, `os` (`os.time`, `os.date`, `os.clock`, `os.difftime`). All **read-only** (`luaL_sandbox`): a plugin cannot change anyone's `string` or `table`.
- Left out: `loadstring`, `load`, `dofile`, `require`, `getfenv`, `setfenv`, `debug`. There is no `io`, and no files, processes, registry or direct network.
- `print(...)` writes to the plugin's log, like `rmw.log`.
- Each plugin has its own VM: one plugin's globals are not seen by another.
- The whole script runs once when it loads (up to 200 ms); after that, only the callbacks it registered run, each for at most **50 ms**. What counts is the processor time the *plugin* used: on a busy PC, waiting for a turn is not a failure. A callback that goes over is interrupted (even inside `string.find` with a pathological pattern) and counts as a failure.
- **Failures:** an error in a callback goes to the log with its line; **3 failures in 5 minutes** stop the plugin (the others go on). `mira plugin status` says why; `mira plugin enable <id>`, or "Try again" in the window, starts it again. A plugin that cannot **start** is tried again by itself three more times (after 2 s, 10 s and 40 s); under `mira plugin dev`, the next save starts it instead.
- Memory: 16 MB per VM. Going over is a "not enough memory" error in the script.

## Values that leave the plugin

What goes to the bar, to `rmw.storage`, to actions or to `rmw.json.encode` must be **data**:

- `nil`, `boolean`, `number` (no `nan`/`inf`), `string` (valid UTF-8, up to 64 KB);
- tables that are a **list** (`{1, 2, 3}`, without holes) **or a record** (`{a = 1}`, text keys of up to 128 bytes), not both;
- up to 16 levels and 10,000 elements.

Functions, threads, buffers and userdata cannot leave (it is an error).

## Reference

### Information

| | |
|---|---|
| `rmw.id: string` | the plugin's id |
| `rmw.version: string` | the version of the API (`"1.2"`) |
| `rmw.language: string` | Mira's language: `"en"` or `"pt-BR"`. When it changes, the plugin starts again |
| `rmw.allowed(name): boolean` | whether the person lets the plugin read that provider or call that action (a question, never an error) |
| `rmw.settings()` | opens this plugin's page in Mira's window. Only in answer to a click |
| `rmw.config: {[string]: any}` | the resolved settings: manifest default ← the plugin's table in the rice (see [manifest.md](manifest.md#where-the-values-come-from)). Widgets have theirs in `w.config` |

### Log

| | |
|---|---|
| `rmw.log(...)` | an information line in the plugin log (`logs\plugins.log`; `mira plugin dev` shows it live) |
| `rmw.warn(...)` | a warning line |

Up to 1 KB per line and 50 lines every 10 s per plugin (the rest is dropped).

### Time

| | |
|---|---|
| `rmw.every(ms, fn): number` | calls `fn()` every `ms` (≥ 250 ms); returns the timer's id |
| `rmw.after(ms, fn): number` | calls `fn()` once after `ms` (≥ 50 ms) |
| `rmw.cancel(id)` | cancels a timer |

Up to 64 timers per plugin; at most 24 h. For something per widget use `w:every`/`w:after` (they are cancelled when the widget leaves the bar).

### Providers (read)

| | |
|---|---|
| `rmw.provider(name): any?` | the current value (or `nil` before the first reading) |
| `rmw.on(name, fn(value))` | calls `fn` when the value **changes** |
| `rmw.off(name)` | stops listening to that provider (until another `rmw.on`): what nobody looks at is not looked up |

Each name must be in `[permissions] providers`. The host reads only what some plugin watches, and stops when nobody does. `audio.apps` and `clipboard` have a value only while some plugin listens with `rmw.on`. Up to 64 `rmw.on` handlers per plugin.

| Provider | Type | Value | Updates |
|---|---|---|---|
| `time` | `RmwTime` | `{ unix: number, offset: number }` (minutes from UTC) | 1 s |
| `system.cpu` | `RmwCpu` | `{ usage: number }` (0–100) | 1 s |
| `system.memory` | `RmwMemory` | `{ usage: number, total: number, available: number }` (% and bytes) | 2 s |
| `network.stats` | `RmwNetwork` | `{ down: number, up: number }` (bytes/s, all adapters) | 1 s |
| `battery` | `RmwBattery` | `{ present: boolean, percent: number, plugged_in: boolean, charging: boolean }` | 10 s |
| `audio.volume` | `RmwVolume` | `{ device: string, level: number, muted: boolean }` (0–100) | when it changes |
| `study` | `{ total: number, today: number, streak: number, phase: string, running: boolean }`: seconds of focus since the first day and today, days in a row, and what the timer is at (`"idle"`, `"focus"`, `"rest"`, `"long-rest"`). Never the subject. Since 1.2 |
| `audio.apps` ⚠ | `{ RmwAudioApp }` | the apps that play sound: a list of `{ id: number, name, level: number, muted: boolean, playing: boolean }` (0–100; empty `name` = Windows' own sounds). Windows is asked several times a second while somebody listens: listen only while the panel is open (see `volume-mixer`) | when it changes |
| `clipboard` ⚠ | `RmwClipboard` | `{ text, at }`: the text just copied (up to 48 KB; a longer one is not reported) and when. [It has its own rules](#the-clipboard) | when something is copied |
| `monitors` | `{ RmwMonitor }` | a list of `{ name, x, y, width, height, dpi, primary }` | 5 s |
| `virtual-desktops` | `RmwDesktops` | `{ count: number, current: number }` (`current` starts at 1) | 1 s |
| `media` ⚠ | `RmwMedia` | `{ session: boolean, playing: boolean, title, artist, album, app }` | when it changes |
| `windows.list` ⚠ | `{ RmwWindow }` | a list of `{ id: number, title, app, active: boolean, minimized: boolean }`, from top to bottom | when it changes (and every 1 s) |
| `tray` ⚠ | `{ RmwTrayIcon }` | the icons of the system tray: a list of `{ id: number, tip, app, promoted: boolean }` (`promoted`: Windows shows it on the taskbar; the others are in the overflow). An icon's picture is `"tray:<id>"` | when it changes (it comes from the bar) |

⚠ = sensitive: highlighted at install.

### Actions (do)

| | |
|---|---|
| `rmw.action(name, args?)` | asks for an action; it does not wait or return anything (the outcome goes to the log) |

Each name must be in `[permissions] actions`.

| Action | Arguments | Does |
|---|---|---|
| `media.control` | `{ command = "toggle" \| "play" \| "pause" \| "next" \| "previous" }` | controls what is playing |
| `audio.app` | `{ id = <id>, level = 0..100 }` or `{ id = <id>, muted = true \| false }` | the volume of an app of `audio.apps`; works while some plugin listens to that provider |
| `clipboard.set` | `{ text = "..." }` | copies a text. Only in answer to a click, and while some plugin listens to `clipboard` |
| `window.activate` | `{ id = <id> }` | like a taskbar button: brings the window to the front, or minimizes it if it is there already |
| `window.focus` | `{ id = <id> }` | brings it to the front |
| `window.minimize` | `{ id = <id> }` | minimizes it |
| `window.close` ⚠ | `{ id = <id> }` | asks the window to close (like the X: the app may ask the person first) |
| `tray.click` | `{ id = <id>, button = "left" \| "right" \| "double" \| "middle" }` | clicks a tray icon (the app gets it as if it were on the taskbar; `right` opens its menu) |
| `rice.apply` | `{ rice = "<folder>" }` | applies a rice **that comes with the plugin** (a folder with a `rice.toml` inside the plugin's folder) |
| `rice.undo` | — or `{ rice = "<folder>" }` | undoes the last change of rice; with `rice`, takes off only the **plugin's** rice, and only if it is still the one on the screen (what the person applied later stays) |
| `wallpaper.next` | — | next picture of the slideshow |
| `launch.app` | `{ app = "<id>" }` | opens an installed app by its id in Start's "All apps" list (`mira apps` lists the ids); never a path or arguments |
| `bar.toggle`, `bar.on`, `bar.off` | — | shows/hides the bar |
| `appearance.toggle`, `appearance.dark`, `appearance.light` | — | dark/light mode |

Window actions use the `id` of `windows.list`, and `tray.click` that of `tray` (both need the bar running). Actions asked for during a click on the widget, or during an action the person called, count as **the person's**; those from timers and providers count as **automatic** (the same priority rules as the rules in `settings.toml`).

### Your own actions (`kind = "action"`)

| | |
|---|---|
| `rmw.onaction(name, fn(args))` | answers the action `name`, declared in `[[action]]`; `args` is the caller's table (or an empty one) |

Callers use `<id>:<name>`: `mira action io.github.you.focus:toggle`, a `[[hotkey]]` or a rule.

### Widgets (`kind = "bar.widget"`)

| | |
|---|---|
| `rmw.widget(fn(w))` | `fn` is called for **each place** where the widget shows (two bars = two calls) |
| `w.id: string` | identifies this place |
| `w.config` | the settings of this place (default ← rice ← the item's table in the `[[bar]]`) |
| `w:set({ prop = value, ... })` or `w:set("prop", value)` | changes properties declared in `[widget.properties]`; the type is checked |
| `w:on("callback", fn(...))` | answers a callback of `[widget.callbacks]`, with the declared arguments |
| `w:every(ms, fn)`, `w:after(ms, fn)` | timers of this place |
| `w:onclose(fn)` | called when the place goes away (another rice, the bar turned off) |

Changes go to the bar **in batches**, at most every 250 ms per place; the answer to a click goes at once. The bar keeps the last values: if the host restarts (or the plugin is reloaded), the widget keeps showing them until the script answers. The `.slint` side is in [widgets.md](widgets.md).

### Panel (`[panel]`)

A click on the widget can open a panel beside the bar, in its colors. One at a time, for all plugins; it closes with Esc, with a click outside or with another click on the widget. Its drawing is another `.slint` component ([widgets.md](widgets.md#the-panel)). `w.panel` exists only when `plugin.toml` has `[panel]`.

| | |
|---|---|
| `w.panel:set({ prop = value, ... })` or `w.panel:set("prop", value)` | the properties of `[panel.properties]`. While the panel is closed they are kept on the script's side, and go to the bar when it opens |
| `w.panel:on("callback", fn(...))` | answers a callback of `[panel.callbacks]` |
| `w.panel:open()` | opens it. **Only in answer to a click** (in a timer it is an error) |
| `w.panel:close()` | closes it |
| `w.panel:onclose(fn)` | called when it closes, whoever closed it |

Once it is closed, the bar forgets everything it showed.

### The clipboard

What is copied can be anything, so `clipboard` has rules no other provider has:

- a plugin that asks for it **may not** ask for `network` or `storage`: the manifest is refused. The text has no way out of the PC and no way to the disk;
- **it works only after the person turns the plugin on**, in the window or with `mira plugin enable` (a plugin run with `mira plugin dev` counts as on). A look that has it on the bar does not turn it on. While it is off, `rmw.allowed("clipboard")` is `false`;
- what was copied **before** is not told, and what a password manager marks (`ExcludeClipboardContentFromMonitorProcessing`, `CanIncludeInClipboardHistory` = 0, `Clipboard Viewer Ignore`) is never read;
- none of it goes to the log. Do not write the text with `rmw.log`.

### Storage (`storage = true`)

| | |
|---|---|
| `rmw.storage.get(key): any?` | |
| `rmw.storage.set(key, value)` | `nil` deletes |
| `rmw.storage.remove(key)` | |

Keys of 1 to 128 bytes; up to **1 MB** in all (a `set` that would go over is an error). The host writes it to disk every 5 s (if it changed) and when it ends, in `plugin-data\<id>.json`. It is deleted with the plugin (`mira plugin remove`).

### Network (`network = [...]`)

| | |
|---|---|
| `rmw.http.get(url, options?, fn(response))` | |
| `rmw.http.post(url, body, options?, fn(response))` | `body`: text up to 64 KB, sent as `application/json` |
| `options.headers` | `{ ["Name"] = "value" }`, up to 16 |
| `response` (`RmwHttpResponse`) | `{ status: number, ok: boolean, body: string, type: string, error: string? }` |

- Only `https://`, port 443, to the declared domains (`*.example.com` covers subdomains). Never IP addresses or local names.
- The host makes the request (WinHTTP): **no redirects**, no cookies, no Windows credentials, no proxy. A response over **1 MB** fails: `error` is set and `body` is empty.
- **Four at once, then one every 10 s** per plugin; one over that is answered with `error = "too many requests..."` (not a failure of the plugin). A fifth request while 4 are still waiting is an error in the script.
- The host makes at most 8 requests at a time for all plugins; over that, `error` says so.
- Headers the host controls (`Host`, `Cookie`, `Content-Length`, `Connection`, `Origin`, `Referer`, `Proxy-*`, `Sec-*`...) cannot be set.

### JSON

| | |
|---|---|
| `rmw.json.encode(value): string` | |
| `rmw.json.decode(text): (any?, string?)` | `nil` and the message when the text is not JSON (up to 1 MB, 16 levels, 10,000 elements) |

## A complete widget

```lua
--!strict
local widgets: { [string]: RmwWidget } = {}

local function show(w: RmwWidget, cpu: RmwCpu?)
    if cpu then
        w:set({ text = string.format("CPU %d%%", math.floor(cpu.usage + 0.5)) })
    end
end

rmw.widget(function(w)
    widgets[w.id] = w
    show(w, rmw.provider("system.cpu"))
    w:onclose(function()
        widgets[w.id] = nil
    end)
end)

rmw.on("system.cpu", function(cpu: RmwCpu)
    for _, w in widgets do
        show(w, cpu)
    end
end)
```

More in [`plugins/examples`](../../plugins/examples): weather (network, storage and a panel), quick notes (a field in a panel), the creature (pictures of the plugin and `study`), focus mode (a button, an action and a rice inside the plugin), copied texts and the volume of each app. Smaller ones, each for one thing, are in [`tests/plugins`](../../tests/plugins): a clock, the battery, a list of windows, the tray.

## Compatibility

`api = "^1.0"` accepts any 1.x, and `"^1.1"` any 1.x from 1.1 on. Mira loads a plugin only if `api` accepts the version it has (1.1 now); an incompatible change raises the major version.
