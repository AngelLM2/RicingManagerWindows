--!strict
-- The clock: os.date on a timer. It sends only what changed, so the bar redraws once a minute when it
-- shows no seconds.

local pt = rmw.language == "pt-BR"
local DAYS = { "dom", "seg", "ter", "qua", "qui", "sex", "sáb" }
local MONTHS = { "jan", "fev", "mar", "abr", "mai", "jun", "jul", "ago", "set", "out", "nov", "dez" }

local function stamp(format: string): string
    local ok, text = pcall(function()
        return os.date(format)
    end)
    return if ok and type(text) == "string" then text else "?"
end

local function timeOf(config: RmwConfig): string
    if config.format ~= "" then
        return stamp(config.format)
    end
    local seconds = if config.seconds then ":%S" else ""
    return if config.hours == "12" then stamp("%I:%M" .. seconds .. " %p") else stamp("%H:%M" .. seconds)
end

local function dateOf(config: RmwConfig): string
    if config.date_format ~= "-" then
        return if config.date_format == "" then "" else stamp(config.date_format)
    elseif config.date == "none" then
        return ""
    elseif config.date == "numbers" then
        return stamp(if pt then "%d/%m/%Y" else "%m/%d/%Y")
    elseif pt then
        return string.format("%s, %d %s", DAYS[tonumber(stamp("%w")) :: number + 1], tonumber(stamp("%d")) :: number, MONTHS[tonumber(stamp("%m")) :: number])
    end
    return stamp("%a, %b %d")
end

rmw.widget(function(w)
    local shown = { time = "", date = "", day = "" }
    local function tick()
        local now = {
            time = timeOf(w.config),
            date = dateOf(w.config),
            -- A bar at the side has no room for the whole date.
            day = if dateOf(w.config) ~= "" then stamp(if pt then "%d/%m" else "%m/%d") else "",
        }
        if now.time ~= shown.time or now.date ~= shown.date or now.day ~= shown.day then
            shown = now
            w:set(now)
        end
    end
    tick()
    w:every(1000, tick)
end)
