--!strict
-- Weather from Open-Meteo. The network goes through the plugin host, to api.open-meteo.com only. Each place
-- is asked for once, however many widgets show it; without an answer (no network yet, right after the PC
-- woke up) it asks again soon, then less and less often. The last reading is kept (rmw.storage), so the bar
-- has something to show at once.

local pt = rmw.language == "pt-BR"

type Hour = { at: number, code: number, day: boolean, temperature: number }
type Reading = {
    temperature: number,
    code: number,
    day: boolean,
    highest: number,
    lowest: number,
    hours: { Hour },
    at: number,
}
type Place = { name: string, latitude: number, longitude: number }
-- A place in one unit, and the widgets that show it.
type Feed = {
    key: string,
    place: Place,
    unit: string,
    minutes: number,
    reading: Reading?,
    asking: boolean,
    failed: number, -- times in a row
    timer: number?,
    widgets: { [string]: RmwWidget },
}

local feeds: { [string]: Feed } = {}
local AGAIN = { 5, 15, 30, 60, 120, 300 } -- seconds, by how many times it failed

-- WMO weather interpretation codes, as icons and words.
local function sky(code: number, day: boolean): string
    if code <= 1 then
        return if day then "sun" else "moon"
    elseif code == 2 then
        return if day then "partly" else "cloud"
    elseif code == 3 then
        return "cloud"
    elseif code == 45 or code == 48 then
        return "fog"
    elseif (code >= 71 and code <= 77) or code == 85 or code == 86 then
        return "snow"
    elseif code >= 95 then
        return "storm"
    end
    return if code >= 51 then "rain" else "cloud"
end

local function say(code: number, day: boolean): string
    local icon = sky(code, day)
    if icon == "sun" then
        return if pt then "Ensolarado" else "Sunny"
    elseif icon == "moon" then
        return if pt then "Céu limpo" else "Clear"
    elseif icon == "partly" or code == 2 then
        return if pt then "Algumas nuvens" else "Partly cloudy"
    elseif icon == "fog" then
        return if pt then "Neblina" else "Fog"
    elseif icon == "snow" then
        return if pt then "Neve" else "Snow"
    elseif icon == "storm" then
        return if pt then "Trovoada" else "Thunderstorm"
    elseif icon == "rain" then
        return if pt then "Chuva" else "Rain"
    end
    return if pt then "Nublado" else "Cloudy"
end

local function degrees(value: number): string
    return string.format("%d°", math.floor(value + 0.5))
end

local function placeOf(config: RmwConfig): Place?
    local city = config.city
    if city and city.latitude then
        return city
    elseif config.latitude ~= 0 or config.longitude ~= 0 then
        return { name = config.place, latitude = config.latitude, longitude = config.longitude }
    end
    return nil
end

local function show(w: RmwWidget, feed: Feed?)
    if not feed then
        local words = if pt then "Cidade?" else "City?"
        w:set({ degrees = "", sky = "pin", words = words })
        return
    end
    local reading = feed.reading
    local change = if pt then "Trocar a cidade" else "Another city"
    local name = (string.match(feed.place.name, "^[^,]+")) or feed.place.name
    if not reading then
        local offline = feed.failed > 0
        w:set({ degrees = "", sky = if offline then "offline" else "cloud", words = if offline then "" else "…" })
        w.panel:set({
            place = name,
            degrees = "",
            sky = if offline then "offline" else "cloud",
            words = if not offline
                then (if pt then "Procurando…" else "Looking…")
                elseif pt then "Sem resposta. Tento de novo sozinho."
                else "No answer. It tries again by itself.",
            range = "",
            note = "",
            change = change,
            hours = {},
        })
        return
    end
    local icon = sky(reading.code, reading.day)
    local words = say(reading.code, reading.day)
    w:set({ degrees = degrees(reading.temperature), sky = icon, words = words })
    local hours = {}
    for _, hour in reading.hours do
        table.insert(hours, {
            at = string.format("%02d:00", hour.at),
            sky = sky(hour.code, hour.day),
            degrees = degrees(hour.temperature),
        })
    end
    local old = os.time() - reading.at > 2 * 60 * 60
    w.panel:set({
        place = name,
        degrees = degrees(reading.temperature),
        sky = icon,
        words = words,
        range = string.format("%s / %s", degrees(reading.highest), degrees(reading.lowest)),
        note = if old then string.format(if pt then "Das %s, sem resposta desde então" else "From %s, no answer since", os.date("%H:%M", reading.at)) else "",
        change = change,
        hours = hours,
    })
end

local function showAll(feed: Feed)
    for _, w in feed.widgets do
        show(w, feed)
    end
end

-- What Open-Meteo answered, or nil when it is not what was asked.
local function read(body: string): Reading?
    local data: any = rmw.json.decode(body)
    if type(data) ~= "table" or type(data.current) ~= "table" or type(data.current.temperature_2m) ~= "number" then
        return nil
    end
    local now = data.current
    local daily = data.daily or {}
    local hourly = data.hourly or {}
    local reading: Reading = {
        temperature = now.temperature_2m,
        code = now.weather_code or 3,
        day = now.is_day ~= 0,
        highest = (daily.temperature_2m_max or {})[1] or now.temperature_2m,
        lowest = (daily.temperature_2m_min or {})[1] or now.temperature_2m,
        hours = {},
        at = os.time(),
    }
    local this = string.sub(now.time or "", 1, 13) -- "2026-12-31T23", the place's own
    local skipped = 0
    for i, time in (hourly.time or {}) :: { string } do
        if #reading.hours < 5 and string.sub(time, 1, 13) > this then
            if skipped % 3 == 0 and hourly.temperature_2m and hourly.temperature_2m[i] then
                table.insert(reading.hours, {
                    at = tonumber(string.sub(time, 12, 13)) or 0,
                    code = (hourly.weather_code or {})[i] or 3,
                    day = (hourly.is_day or {})[i] ~= 0,
                    temperature = hourly.temperature_2m[i],
                })
            end
            skipped += 1
        end
    end
    return reading
end

local ask: (feed: Feed) -> ()

local function askLater(feed: Feed, seconds: number)
    if feed.timer then
        rmw.cancel(feed.timer)
    end
    feed.timer = rmw.after(seconds * 1000, function()
        feed.timer = nil
        ask(feed)
    end)
end

function ask(feed: Feed)
    if feed.asking or feeds[feed.key] ~= feed then
        return
    end
    feed.asking = true
    local url = string.format(
        "https://api.open-meteo.com/v1/forecast?latitude=%.2f&longitude=%.2f"
            .. "&current=temperature_2m,weather_code,is_day&hourly=temperature_2m,weather_code,is_day"
            .. "&daily=temperature_2m_max,temperature_2m_min&forecast_days=2&timezone=auto&temperature_unit=%s",
        feed.place.latitude,
        feed.place.longitude,
        feed.unit
    )
    rmw.http.get(url, function(response: RmwHttpResponse)
        feed.asking = false
        if feeds[feed.key] ~= feed then
            return -- nobody shows it any more
        end
        local reading = if response.ok then read(response.body) else nil
        if reading then
            feed.reading = reading
            feed.failed = 0
            rmw.storage.set(feed.key, reading)
            askLater(feed, feed.minutes * 60)
        else
            feed.failed += 1
            rmw.warn("weather: " .. (response.error or ("HTTP " .. response.status)))
            askLater(feed, AGAIN[math.min(feed.failed, #AGAIN)])
        end
        showAll(feed)
    end)
end

rmw.widget(function(w)
    local place = placeOf(w.config)
    local feed: Feed? = nil
    if place then
        local unit: string = w.config.unit
        local key = string.format("v2:%.2f,%.2f,%s", place.latitude, place.longitude, unit)
        local known = feeds[key]
        local mine: Feed = known
            or {
                key = key,
                place = place,
                unit = unit,
                minutes = w.config.minutes,
                reading = rmw.storage.get(key),
                asking = false,
                failed = 0,
                timer = nil,
                widgets = {},
            }
        feeds[key] = mine
        mine.widgets[w.id] = w
        mine.minutes = math.min(mine.minutes, w.config.minutes)
        feed = mine
        if not known then
            ask(mine)
        end
    end
    show(w, feed)
    w:on("clicked", function()
        if feed then
            w.panel:open()
            -- Looked at now: what is more than ten minutes old is asked for again.
            if feed.failed > 0 or not feed.reading or os.time() - feed.reading.at > 10 * 60 then
                ask(feed)
            end
        else
            rmw.settings() -- where the city is chosen
        end
    end)
    w.panel:on("moved", function()
        w.panel:close()
        rmw.settings()
    end)
    w:onclose(function()
        if feed then
            feed.widgets[w.id] = nil
            if next(feed.widgets) == nil then
                if feed.timer then
                    rmw.cancel(feed.timer)
                end
                feeds[feed.key] = nil
            end
        end
    end)
end)
