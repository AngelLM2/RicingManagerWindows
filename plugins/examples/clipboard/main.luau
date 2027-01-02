--!strict
-- The last texts that were copied. They live in this script's memory: closing Mira, or turning
-- this off, forgets them. What a password manager marks as secret never gets here (the host leaves it out).

local pt = rmw.language == "pt-BR"
local on = rmw.allowed("clipboard") -- the person turned it on, in Mira's window

type Copied = { id: number, text: string }
local list: { Copied } = {} -- the newest first
local nextId = 1
local widgets: { [string]: RmwWidget } = {}

-- One line of it, for the list.
local function line(text: string): string
    local flat = string.gsub(string.sub(text, 1, 800), "%s+", " ")
    flat = string.gsub(flat, "^ ", "")
    local length = utf8.len(flat)
    if length == nil then -- cut in the middle of a character
        for back = 1, 3 do
            local shorter = string.sub(flat, 1, #flat - back)
            length = utf8.len(shorter)
            if length then
                flat = shorter
                break
            end
        end
    end
    if length and length > 120 then
        return string.sub(flat, 1, (utf8.offset(flat, 121) or 121) - 1)
    end
    return flat
end

local function entries(): { { id: number, text: string } }
    local rows = {}
    for _, copied in list do
        table.insert(rows, { id = copied.id, text = line(copied.text) })
    end
    return rows
end

local function tell(w: RmwWidget)
    w.panel:set({
        kept = on,
        title = if pt then "Textos copiados" else "Copied texts",
        words = if not on
            then (if pt
                then "Os últimos textos que você copiar ficam aqui, só na memória. Senhas marcadas como secretas nunca entram. Para começar, ligue na janela do Mira: o botão leva até lá."
                else "The last texts you copy stay here, in memory only. Passwords marked as secret never get in. To begin, turn it on in Mira's window: the button takes you there.")
            elseif #list == 0 then (if pt then "Copie um texto e ele aparece aqui." else "Copy a text and it shows up here.")
            else "",
        ["turn-on"] = if pt then "Abrir e ligar" else "Open and turn on",
        clear = if pt then "Limpar" else "Clear",
        remove = if pt then "Tirar da lista" else "Remove from the list",
        entries = entries(),
    })
end

local function tellAll()
    for _, w in widgets do
        tell(w)
    end
end

local function find(id: number): number?
    for i, copied in list do
        if copied.id == id then
            return i
        end
    end
    return nil
end

local function keep(text: string, most: number)
    for i, copied in list do
        if copied.text == text then
            table.remove(list, i) -- again: it goes to the top
            break
        end
    end
    table.insert(list, 1, { id = nextId, text = text })
    nextId += 1
    while #list > most do
        table.remove(list)
    end
end

rmw.widget(function(w)
    widgets[w.id] = w
    w:set({ kept = on })
    tell(w)
    w:on("clicked", function()
        w.panel:open()
    end)
    w.panel:on("wanted", function()
        w.panel:close()
        rmw.settings()
    end)
    w.panel:on("pick", function(id: number)
        local i = find(id)
        if i then
            rmw.action("clipboard.set", { text = list[i].text })
        end
        w.panel:close()
    end)
    w.panel:on("drop", function(id: number)
        local i = find(id)
        if i then
            table.remove(list, i)
            tellAll()
        end
    end)
    w.panel:on("emptied", function()
        list = {}
        tellAll()
    end)
    w:onclose(function()
        widgets[w.id] = nil
    end)
end)

if on then
    rmw.on("clipboard", function(copied: RmwClipboard)
        if string.find(copied.text, "%S") then
            keep(copied.text, rmw.config.most)
            tellAll()
        end
    end)
end
