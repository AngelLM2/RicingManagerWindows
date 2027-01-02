# File formats

A look (a *rice*) is a folder with a `rice.toml` and its files. Save the file and Mira applies what changed. `mira validate <folder>` says what is wrong in it, by line and column.

## rice.toml

```toml
schema = 1

[meta]
name = "Tokyo Night"

[appearance]
mode = "schedule"              # or "dark", "light", "mixed" (light apps, dark bar)
accent = "#7aa2f7"

[appearance.schedule]
light_at = "07:00"
dark_at = "19:00"

[sounds]
scheme = "none"                # or pack = "glass", "wood", "drops", "arcade", "soft", "aero"; or your own .wav files

[icons.apps]
"firefox.exe" = "assets/icons/fox.ico"

[lockscreen]
image = "assets/lock.jpg"
widgets = ["calendar", "moon"] # drawn on the picture: nothing runs on the lock screen

[windows]                      # every app's windows (Windows 11)
corners = "small"
border = "#7aa2f7"
backdrop = "mica"
```

### Wallpaper

```toml
[[wallpaper.monitor]]
match = "primary"              # or "all", "left", "edid:<key>" (mira monitors lists them)
kind = "video"                 # or "slideshow": a folder, with interval = <seconds>; without it, a picture
source = "assets/loop.mp4"
fallback_image = "assets/loop.jpg"
fit = "fill"

[wallpaper.policy]
pause_on_fullscreen = true
pause_on_battery = true
pause_when_covered = true
fps_limit = 30
```

### Bars

As many as you like.

```toml
[[bar]]
monitor = "primary"
position = "bottom"            # top, bottom, left, right
mode = "reserve"               # or "float": over the windows
thickness = 44
length = "100%"                # or in pixels: 900
margin = [0, 0]                # [vertical, horizontal] or [top, right, bottom, left]
radius = 0
background = { kind = "acrylic", tint = "palette.night", opacity = 0.4 }  # solid, transparent, acrylic, mica, crystal, smoke, metal, pearl
autohide = false
hide_native_taskbar = true
left = ["start", "desktops", "windows"]
center = ["clock"]
right = ["tray", "media", "cpu", "memory", "network", "volume", "battery", "notifications",
         { id = "clock", format = "%d/%m/%Y" }]
```

Some pieces have settings of their own: `{ id = "dock", icons = "line", labels = true }`, `{ id = "tray", show = "promoted" }` (or `"all"`), `{ id = "network", label = true }`, `{ id = "clock", date = "" }`.

### Widgets, pet, island and pointers

```toml
[[widget]]
kind = "clock"                 # calendar, music, photos, weather, countdown, habits, tasks, water, moon, system, note, eyes, study
anchor = "top-right"           # the corner its place is measured from
x = 32
y = 32
size = "medium"                # small, medium, large; stretching it writes its width and height
style = "glass"                # solid, clear...

[pet]
kind = "cat"                   # "mini": the same in large pixels; "eyes"
coat = "calico"                # orange, black, white, gray, siamese, tuxedo, tabby
size = "medium"

[island]
shows = ["music", "volume", "timer", "tasks", "files"]

[cursors]
style = "heart"                # soft, neon, candy, glass, cat, sword, magic, rocket, pixel, dot, classic
fill = "palette.pink"
outline = "palette.night"
```

### Plugins

```toml
[plugins]
requires = ["io.github.angellm2.now-playing"]

[[bar]]
right = ["io.github.angellm2.now-playing", "clock"]
```

## settings.toml

Yours, whatever the look: `%LOCALAPPDATA%\Mira\config\settings.toml`. It is read again as soon as you save it.

```toml
[core]
keep_in_tray = true            # false: nothing stays running without hotkeys, rules or a schedule

[ui]
language = "en"                # or "pt-BR"; without it, Windows' language

[[hotkey]]
keys = "Win+Alt+D"
action = "appearance.toggle"

[[hotkey]]
keys = "Ctrl+Win+Alt+N"
action = "rice.apply"
rice = 'C:\Rices\night'

[[rule]]
when = "battery"               # "time" (with at = "HH:MM"), "battery", "ac", "monitor-connected"
action = "appearance.dark"

[tiling]
enabled = true
mode = "linux"                 # workspaces 1 to 9 on each monitor; "mac": Windows' own desktops
layout = "dwindle"             # master-stack, columns, monocle, floating...
gap = 8
border_color = "#89b4fa"

[tiling.keys]                  # the ones left out stay as they come; "" takes one away
float = "Ctrl+Alt+G"
workspace = "Alt+Win+#"        # # is the number of the workspace

[[tiling.rule]]
app = "Calculator.exe"         # also class = "..." and title = "..."
do = "float"                   # or "ignore", "workspace" (with workspace = N)
```

**Actions:** `rice.apply`, `rice.undo`, `restore.original`, `appearance.toggle`, `appearance.dark`, `appearance.light`, `bar.toggle`, `bar.on`, `bar.off`, `wallpaper.next`, `wallpaper.sound`, `launch.app` (with `app = "<id>"`, from `mira apps`), and the plugins' own, as `<plugin id>:<action>`.
