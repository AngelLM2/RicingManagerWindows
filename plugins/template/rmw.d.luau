-- Mira plugin API 1.1: type definitions for luau-lsp (docs/plugins/api.md).
-- VS Code, in .vscode/settings.json:
--   "luau-lsp.platform.type": "standard",
--   "luau-lsp.types.definitionFiles": ["rmw.d.luau"]
-- The tests type-check every example plugin against this file (tests/unit/PluginTypesTests.cpp).

export type RmwConfig = { [string]: any }
export type RmwArgs = { [string]: any }

-- Types to annotate with (`function(cpu: RmwCpu)`): what providers give (rmw.provider and
-- rmw.on); "monitors", "windows.list" and "tray" give lists of RmwMonitor, RmwWindow and
-- RmwTrayIcon.
export type RmwTime = { unix: number, offset: number }
export type RmwCpu = { usage: number }
export type RmwMemory = { usage: number, total: number, available: number }
export type RmwNetwork = { down: number, up: number }
export type RmwBattery = { present: boolean, percent: number, plugged_in: boolean, charging: boolean }
-- "study" (1.2): seconds of focus since the first day and today, days in a row, and "idle", "focus", "rest" or "long-rest".
export type RmwStudy = { total: number, today: number, streak: number, phase: string, running: boolean }
export type RmwVolume = { device: string, level: number, muted: boolean }
-- "audio.apps": a list of these, asked of Windows only while somebody listens (rmw.on, rmw.off); name "" is
-- Windows' own sounds. level 0 to 100.
export type RmwAudioApp = { id: number, name: string, level: number, muted: boolean, playing: boolean }
-- "clipboard": the text just copied, and when (os.time).
export type RmwClipboard = { text: string, at: number }
export type RmwMonitor = {
    name: string,
    x: number,
    y: number,
    width: number,
    height: number,
    dpi: number,
    primary: boolean,
}
export type RmwDesktops = { count: number, current: number }
export type RmwMedia = {
    session: boolean,
    playing: boolean,
    title: string,
    artist: string,
    album: string,
    app: string,
}
export type RmwWindow = { id: number, title: string, app: string, active: boolean, minimized: boolean }
-- An icon of the system tray: "tray:<id>" is its picture in a widget; promoted = Windows shows it
-- on its taskbar (the others are in the overflow).
export type RmwTrayIcon = { id: number, tip: string, app: string, promoted: boolean }

-- Each needs the name in [permissions] providers.
export type RmwProviderName =
    "time"
    | "system.cpu"
    | "system.memory"
    | "network.stats"
    | "battery" | "study"
    | "audio.volume"
    | "audio.apps"
    | "clipboard"
    | "monitors"
    | "virtual-desktops"
    | "media"
    | "windows.list"
    | "tray"

export type RmwActionName =
    "media.control"
    | "audio.app"
    | "clipboard.set"
    | "window.activate"
    | "window.focus"
    | "window.minimize"
    | "window.close"
    | "tray.click"
    | "rice.apply"
    | "rice.undo"
    | "wallpaper.next"
    | "launch.app"
    | "bar.toggle"
    | "bar.on"
    | "bar.off"
    | "appearance.toggle"
    | "appearance.dark"
    | "appearance.light"

export type RmwHttpResponse = { status: number, ok: boolean, body: string, type: string, error: string? }
export type RmwHttpOptions = { headers: { [string]: string }? }
export type RmwHttpCallback = (response: RmwHttpResponse) -> ()

-- What a click on the widget opens beside the bar ([panel] in plugin.toml). One at a time; it closes with Esc
-- or a click anywhere else.
export type RmwPanel = {
    -- Like w:set, for [panel.properties]; kept while it is closed, shown when it opens.
    set: (self: RmwPanel, properties: { [string]: any } | string, value: any?) -> (),
    on: (self: RmwPanel, callback: string, fn: (...any) -> ()) -> (),
    -- Only in answer to a click.
    open: (self: RmwPanel) -> (),
    close: (self: RmwPanel) -> (),
    onclose: (self: RmwPanel, fn: () -> ()) -> (),
}

-- One place where a bar.widget shows (rmw.widget).
export type RmwWidget = {
    id: string,
    config: RmwConfig,
    -- w:set({ name = value, ... }) or w:set("name", value): properties of [widget.properties].
    set: (self: RmwWidget, properties: { [string]: any } | string, value: any?) -> (),
    -- A callback of [widget.callbacks], with the arguments it declares.
    on: (self: RmwWidget, callback: string, fn: (...any) -> ()) -> (),
    every: (self: RmwWidget, ms: number, fn: () -> ()) -> number?,
    after: (self: RmwWidget, ms: number, fn: () -> ()) -> number?,
    onclose: (self: RmwWidget, fn: () -> ()) -> (),
    -- There only when plugin.toml has [panel].
    panel: RmwPanel,
}

declare rmw: {
    id: string,
    version: string,
    config: RmwConfig,
    -- Mira's: "en" or "pt-BR".
    language: string,

    log: (...any) -> (),
    warn: (...any) -> (),

    every: (ms: number, fn: () -> ()) -> number,
    after: (ms: number, fn: () -> ()) -> number,
    cancel: (id: number) -> (),

    -- The value (nil before the first reading) and its changes. Name the type where you take it:
    --   rmw.on("system.cpu", function(cpu: RmwCpu) ... end)
    --   local battery: RmwBattery? = rmw.provider("battery")
    provider: (name: RmwProviderName) -> any,
    on: (name: RmwProviderName, fn: (value: any) -> ()) -> (),
    -- No more of it, until rmw.on again.
    off: (name: RmwProviderName) -> (),
    -- Whether the person lets this plugin read that provider, or call that action.
    allowed: (name: RmwProviderName | RmwActionName) -> boolean,
    -- This plugin's place in Mira's window; only in answer to a click.
    settings: () -> (),

    -- Needs the name in [permissions] actions. Fire and forget: the outcome goes to the log.
    action: (name: RmwActionName, args: RmwArgs?) -> (),
    -- Answers "<plugin id>:<name>" (hotkeys, rules, mira action); the name is in [[action]].
    onaction: (name: string, fn: (args: RmwArgs) -> ()) -> (),

    widget: (fn: (w: RmwWidget) -> ()) -> (),

    -- [permissions] storage = true; 1 MB in all.
    storage: {
        get: (key: string) -> any,
        set: (key: string, value: any) -> (),
        remove: (key: string) -> (),
    },

    -- [permissions] network = ["api.example.com"]; https only, a few at once, then one every 10 s.
    http: {
        get: ((url: string, fn: RmwHttpCallback) -> ())
            & ((url: string, options: RmwHttpOptions, fn: RmwHttpCallback) -> ()),
        post: ((url: string, body: string, fn: RmwHttpCallback) -> ())
            & ((url: string, body: string, options: RmwHttpOptions, fn: RmwHttpCallback) -> ()),
    },

    json: {
        encode: (value: any) -> string,
        decode: (text: string) -> (any, string?),
    },
}
