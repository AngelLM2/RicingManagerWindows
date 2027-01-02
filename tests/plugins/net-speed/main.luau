--!strict
-- How fast the internet is going, in the fewest figures that say it: nothing below 1 KB, one decimal
-- only for small megabytes.

local comma = rmw.language == "pt-BR"
local widgets: { [string]: RmwWidget } = {}
local shown: { [string]: string } = {}

local function speed(bytes: number): string
    local kilobytes = bytes / 1024
    if kilobytes < 1 then
        return "0 KB/s"
    elseif kilobytes < 1000 then
        return string.format("%d KB/s", math.floor(kilobytes + 0.5))
    end
    local megabytes = kilobytes / 1024
    local text = string.format(if megabytes < 9.95 then "%.1f MB/s" else "%.0f MB/s", megabytes)
    return if comma then (string.gsub(text, "%.", ",")) else text
end

local function draw(w: RmwWidget, network: RmwNetwork?)
    local down = speed(if network then network.down else 0)
    local up = speed(if network then network.up else 0)
    local words = down .. up
    if shown[w.id] ~= words then -- the same again: the bar need not hear it
        shown[w.id] = words
        w:set({ down = down, up = up, sends = w.config.up, busy = words ~= "0 KB/s0 KB/s" })
    end
end

rmw.widget(function(w)
    widgets[w.id] = w
    draw(w, rmw.provider("network.stats"))
    w:onclose(function()
        widgets[w.id] = nil
        shown[w.id] = nil
    end)
end)

rmw.on("network.stats", function(network: RmwNetwork)
    for _, w in widgets do
        draw(w, network)
    end
end)
