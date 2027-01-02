--!strict
-- The volume of each app. Windows is asked only while the panel is open: closed, this does nothing at all.

local pt = rmw.language == "pt-BR"
local open: RmwWidget? = nil
-- What the hand has just set: Windows answers a moment later, and until then the slider must not go back.
type Held = { level: number?, muted: boolean?, at: number }
local held: { [number]: Held } = {}
local HOLDS = 0.9 -- seconds
local last: { RmwAudioApp } = {}

local function hold(id: number, level: number?, muted: boolean?)
    local before = held[id]
    held[id] = {
        level = if level ~= nil then level elseif before then before.level else nil,
        muted = if muted ~= nil then muted elseif before then before.muted else nil,
        at = os.clock(),
    }
end

local function draw(w: RmwWidget, apps: { RmwAudioApp })
    last = apps
    local rows = {}
    for _, app in apps do
        local mine: Held? = held[app.id]
        if mine and os.clock() - mine.at > HOLDS then
            held[app.id] = nil
            mine = nil
        end
        table.insert(rows, {
            id = app.id,
            name = if app.name ~= "" then app.name elseif pt then "Sons do Windows" else "Windows sounds",
            level = (if mine and mine.level then mine.level else app.level) / 100,
            muted = if mine and mine.muted ~= nil then mine.muted else app.muted,
            playing = app.playing,
        })
    end
    table.sort(rows, function(a, b)
        return string.lower(a.name) < string.lower(b.name)
    end)
    w.panel:set({
        apps = rows,
        words = if #rows > 0
            then ""
            elseif pt then "Nenhum app está tocando nada agora."
            else "No app is playing anything now.",
    })
end

rmw.widget(function(w)
    w.panel:set({
        title = if pt then "Volume de cada app" else "Volume of each app",
        mute = if pt then "Silenciar" else "Mute",
    })
    w:on("clicked", function()
        open = w
        rmw.on("audio.apps", function(apps: { RmwAudioApp })
            if open then
                draw(open, apps)
            end
        end)
        w.panel:open()
    end)
    w.panel:on("level", function(id: number, level: number)
        local whole = math.floor(level * 100 + 0.5)
        hold(id, whole, nil)
        rmw.action("audio.app", { id = id, level = whole })
        draw(w, last)
    end)
    w.panel:on("mutes", function(id: number, muted: boolean)
        hold(id, nil, muted)
        rmw.action("audio.app", { id = id, muted = muted })
        draw(w, last)
    end)
    w.panel:onclose(function()
        open = nil
        held = {}
        rmw.off("audio.apps")
    end)
end)
