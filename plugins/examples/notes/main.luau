--!strict
-- Quick notes: what is written is kept in the plugin's own storage, the newest first. Nothing leaves the PC.

type Note = { id: number, text: string, at: number }

local pt = rmw.language == "pt-BR"
local MOST = 60
local LONGEST = 2000 -- characters of one
local notes: { Note } = {}
local nextId = 1
local editing = 0 -- the note that is open, 0: a new one
local draft = "" -- what was being written when the panel closed
local fresh = 0 -- one more each time the field takes `draft` again
local ready = 0 -- one more each time the field takes the keyboard
local gone: Note? = nil -- the last one deleted, for "undo"
local widgets: { [string]: RmwWidget } = {}

local function clean(text: string): string
    local cut = utf8.len(text)
    if cut and cut > LONGEST then
        text = string.sub(text, 1, (utf8.offset(text, LONGEST + 1) or #text + 1) - 1)
    end
    return (string.gsub(string.gsub(text, "^%s+", ""), "%s+$", ""))
end

local function when(at: number): string
    local today = os.date("%Y%m%d")
    if os.date("%Y%m%d", at) == today then
        return os.date("%H:%M", at) :: string
    end
    return os.date(if pt then "%d/%m" else "%m/%d", at) :: string
end

local function keep()
    rmw.storage.set("notes", notes)
    rmw.storage.set("next", nextId)
end

local function show()
    local rows = {}
    for _, note in notes do
        table.insert(rows, { id = note.id, text = note.text, when = when(note.at) })
    end
    for _, w in widgets do
        w:set({ count = #notes })
        w.panel:set({ notes = rows, editing = editing, draft = draft, fresh = fresh, back = if gone then (if pt then "Desfazer" else "Undo") else "" })
    end
end

local function placeOf(id: number): number?
    for i, note in notes do
        if note.id == id then
            return i
        end
    end
    return nil
end

-- The field shows this from now on.
local function write(text: string)
    draft = text
    fresh += 1
end

local kept = rmw.storage.get("notes")
if type(kept) == "table" then
    for _, note in kept do
        if type(note) == "table" and type(note.id) == "number" and type(note.text) == "string" and type(note.at) == "number" and #notes < MOST then
            table.insert(notes, { id = note.id, text = note.text, at = note.at })
            nextId = math.max(nextId, note.id + 1)
        end
    end
end
local was = rmw.storage.get("draft")
draft = if type(was) == "string" then was else ""

rmw.widget(function(w)
    widgets[w.id] = w
    w:set({ label = if pt then "Notas" else "Notes" })
    w.panel:set({
        title = if pt then "Notas" else "Notes",
        hint = if pt then "Escreva e aperte Ctrl+Enter" else "Write, then Ctrl+Enter",
        save = if pt then "Guardar" else "Keep",
        empty = if pt then "Nenhuma nota ainda." else "No notes yet.",
        delete = if pt then "Apagar" else "Delete",
    })
    w:on("clicked", function()
        fresh += 1
        show()
        w.panel:open()
        -- As it opens the panel takes the keyboard for itself, for Esc: the field has it right after.
        for _, later in { 60, 200 } do
            rmw.after(later, function()
                ready += 1
                w.panel:set({ ready = ready })
            end)
        end
    end)
    w.panel:on("typed", function(text: string)
        draft = text
    end)
    w.panel:on("keep", function(text: string)
        local said = clean(text)
        local at = placeOf(editing)
        if said ~= "" then
            local note: Note = { id = if at then editing else nextId, text = said, at = os.time() }
            if at then
                table.remove(notes, at)
            else
                nextId += 1
            end
            table.insert(notes, 1, note)
            while #notes > MOST do
                table.remove(notes)
            end
            keep()
        end
        editing = 0
        gone = nil
        write("")
        rmw.storage.remove("draft")
        show()
    end)
    w.panel:on("edit", function(id: number)
        local at = placeOf(id)
        editing = if at and editing ~= id then id else 0
        write(if at and editing ~= 0 then notes[at].text else "")
        show()
    end)
    w.panel:on("remove", function(id: number)
        local at = placeOf(id)
        if at then
            gone = table.remove(notes, at)
            if editing == id then
                editing = 0
                write("")
            end
            keep()
            show()
        end
    end)
    w.panel:on("undo", function()
        if gone then
            table.insert(notes, 1, gone)
            gone = nil
            keep()
            show()
        end
    end)
    w.panel:onclose(function()
        -- What was half written is there the next time.
        rmw.storage.set("draft", if editing == 0 and draft ~= "" then draft else nil)
        if editing ~= 0 then
            editing = 0
            write("")
        end
        gone = nil
    end)
    w:onclose(function()
        widgets[w.id] = nil
    end)
    show()
end)
