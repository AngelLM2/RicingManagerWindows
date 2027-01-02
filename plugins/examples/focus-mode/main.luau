--!strict
-- Focus mode: a button on the bar, and an action for hotkeys, rules and `mira action`. On: the look in the "focus"
-- folder of this plugin applies, and the bar stays (or goes too, if the person chose so). Off: that look is taken back;
-- if another one was put on meanwhile, it stays. The state is kept, so a restart does not lose track.

local pt = rmw.language == "pt-BR"
local widgets: { [string]: RmwWidget } = {}

local function on(): boolean
    return rmw.storage.get("on") == true
end

local function tell()
    for _, w in widgets do
        w:set({
            lit = on(),
            label = if on() then (if pt then "Sair do modo foco" else "Leave focus mode") else (if pt then "Modo foco" else "Focus mode"),
        })
    end
end

local function toggle()
    if on() then
        rmw.action("rice.undo", { rice = "focus" })
        if rmw.storage.get("hid") == true then
            rmw.action("bar.on")
        end
        rmw.storage.set("hid", nil)
        rmw.storage.set("on", false)
    else
        if rmw.config.hide == true then
            rmw.action("bar.off")
            rmw.storage.set("hid", true)
        end
        rmw.action("rice.apply", { rice = "focus" })
        rmw.storage.set("on", true)
    end
    rmw.log(if on() then "focus mode on" else "focus mode off")
    tell()
end

rmw.onaction("toggle", function()
    toggle()
end)

rmw.widget(function(w)
    widgets[w.id] = w
    w:on("clicked", toggle)
    w:onclose(function()
        widgets[w.id] = nil
    end)
    tell()
end)
