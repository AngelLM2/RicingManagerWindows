--!strict
-- The volume of each app. Windows is asked only while the panel is open: closed, this does nothing at all.

local pt = rmw.language == "pt-BR"
local open: RmwWidget? = nil

local function draw(w: RmwWidget, apps: { RmwAudioApp })
    local rows = {}
    for _, app in apps do
        table.insert(rows, {
            id = app.id,
            name = if app.name ~= "" then app.name elseif pt then "Sons do Windows" else "Windows sounds",
            level = app.level / 100,
            muted = app.muted,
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
        rmw.action("audio.app", { id = id, level = math.floor(level * 100 + 0.5) })
    end)
    w.panel:on("mutes", function(id: number, muted: boolean)
        rmw.action("audio.app", { id = id, muted = muted })
    end)
    w.panel:onclose(function()
        open = nil
        rmw.off("audio.apps")
    end)
end)
