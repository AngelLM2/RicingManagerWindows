--!strict
-- One creature, whichever the person likes: what it does next (a walk to somewhere else, or a while sitting), and the
-- panel where it is changed. The pictures are made by tools/creature.

type Coat = { id: string, en: string, pt: string }
type Animal = { id: string, en: string, pt: string, coats: { Coat } }

local pt = rmw.language == "pt-BR"

local function coat(id: string, en: string, other: string): Coat
    return { id = id, en = en, pt = other }
end

local ANIMALS: { Animal } = {
    { id = "brasa", en = "Brasa", pt = "Brasa", coats = { coat("ember", "Ember", "Brasa"), coat("ash", "Ash", "Cinza"), coat("blue", "Blue flame", "Chama azul") } },
    { id = "broto", en = "Broto", pt = "Broto", coats = { coat("forest", "Forest", "Mata"), coat("autumn", "Autumn", "Outono"), coat("ipe", "Pink ipe", "Ipê-rosa") } },
    { id = "faisca", en = "Faísca", pt = "Faísca", coats = { coat("storm", "Storm", "Tempestade"), coat("aurora", "Aurora", "Aurora"), coat("sunset", "Sunset", "Crepúsculo") } },
    { id = "mare", en = "Maré", pt = "Maré", coats = { coat("river", "River", "Rio"), coat("sea", "Sea", "Mar"), coat("dusk", "Dusk", "Entardecer") } },
    { id = "dog", en = "Puppy", pt = "Cachorrinho", coats = { coat("caramel", "Caramel", "Caramelo"), coat("spot", "Spot", "Malhado"), coat("cocoa", "Cocoa", "Chocolate"), coat("cloud", "Cloud", "Nuvem") } },
    { id = "rabbit", en = "Bunny", pt = "Coelhinho", coats = { coat("snow", "Snow", "Neve"), coat("hazel", "Hazel", "Avelã"), coat("dutch", "Dutch", "Bicolor"), coat("lilac", "Lilac", "Lilás") } },
    { id = "hamster", en = "Hamster", pt = "Hamster", coats = { coat("honey", "Honey", "Mel"), coat("pearl", "Pearl", "Pérola"), coat("cinnamon", "Cinnamon", "Canela"), coat("smoke", "Smoke", "Fumaça") } },
}
local LEAST, MOST = 46, 400 -- its room, in pixels

-- How far along it is, by all the time the person has focused, in hours (as the pet of the bar: rmw/bar/Buddy.hpp).
type Stage = { hours: number, size: number, en: string, pt: string }
local STAGES: { Stage } = {
    { hours = 0, size = 0.76, en = "Cub", pt = "Filhote" },
    { hours = 5, size = 0.88, en = "Young", pt = "Jovem" },
    { hours = 25, size = 1, en = "Grown", pt = "Adulto" },
    { hours = 100, size = 1.1, en = "Legend", pt = "Lendário" },
}

local widgets: { [string]: RmwWidget } = {}

local function named(id: any): Animal
    for _, animal in ANIMALS do
        if animal.id == id then
            return animal
        end
    end
    return ANIMALS[1]
end

-- The coat of an animal that was chosen last, its first if none was.
local function wears(animal: Animal): Coat
    local id = rmw.storage.get("coat-" .. animal.id)
    for _, one in animal.coats do
        if one.id == id then
            return one
        end
    end
    return animal.coats[1]
end

local function art(animal: Animal, one: Coat, collar: boolean): string
    return "art/" .. animal.id .. "-" .. one.id .. (if collar then "-collar" else "") .. ".png"
end

local function hours(): number
    local study: RmwStudy? = rmw.provider("study")
    return if study then study.total / 3600 else 0
end

local function grows(): boolean
    return rmw.storage.get("grows") ~= false
end

-- Its place in STAGES. Who would rather it did not grow has a grown one.
local function stageOf(): number
    if not grows() then
        return 3
    end
    local at = 1
    for i, stage in STAGES do
        if hours() >= stage.hours then
            at = i
        end
    end
    return at
end

-- "3 h 20 min of focus to Grown"
local function toNext(at: number): string
    local after = STAGES[at + 1]
    if not grows() then
        return ""
    elseif not after then
        return if pt then string.format("%d h de foco", math.floor(hours())) else string.format("%d h of focus", math.floor(hours()))
    end
    local minutes = math.ceil((after.hours - hours()) * 60)
    local long = if minutes >= 60 then string.format("%d h %02d min", minutes // 60, minutes % 60) else string.format("%d min", minutes)
    return if pt then string.format("Faltam %s de foco para %s", long, after.pt) else string.format("%s of focus to %s", long, after.en)
end

local function roomOf(): number
    local kept = rmw.storage.get("room")
    return if type(kept) == "number" then math.clamp(kept, LEAST, MOST) else 130
end

local function dress()
    local now = named(rmw.storage.get("animal"))
    local worn = wears(now)
    local at = stageOf()
    local stage, after = STAGES[at], STAGES[at + 1]
    local animals, coats = {}, {}
    for _, animal in ANIMALS do
        table.insert(animals, {
            id = animal.id,
            name = if pt then animal.pt else animal.en,
            sheet = art(animal, wears(animal), at > 1),
            there = animal == now,
        })
    end
    for _, one in now.coats do
        table.insert(coats, { id = one.id, name = if pt then one.pt else one.en, sheet = art(now, one, at > 1), there = one == worn })
    end
    for _, w in widgets do
        w:set({ sheet = art(now, worn, at > 1), room = roomOf(), grown = stage.size, legend = at == 4 })
        w.panel:set({
            animals = animals,
            coats = coats,
            room = (roomOf() - LEAST) / (MOST - LEAST),
            stage = if grows() then (if pt then stage.pt else stage.en) else "",
            next = toNext(at),
            part = if after then math.clamp((hours() - stage.hours) / (after.hours - stage.hours), 0, 1) else 1,
            growing = grows(),
        })
    end
end

rmw.widget(function(w)
    widgets[w.id] = w
    local at = 0.5
    local steps = 0
    local function act()
        -- Most of the time it just sits there, and costs nothing.
        local whim = math.random()
        if whim < 0.16 then
            local goal = math.random()
            if math.abs(goal - at) < 0.3 then
                goal = if at < 0.5 then math.min(1, at + 0.45) else math.max(0, at - 0.45)
            end
            steps += 32
            w:set({ act = if goal > at then 1 else 2, goal = goal, steps = steps })
            at = goal
        elseif whim < 0.26 then
            steps += 8
            w:set({ act = 0, steps = steps })
        end
    end
    w:set({ change = if pt then "Modificar" else "Modify" })
    w.panel:set({
        title = if pt then "Modificar o bichinho" else "Modify the creature",
        furs = if pt then "Pelagem" else "Coat",
        space = if pt then "Espaço para andar" else "Room to walk",
        grows = if pt then "Cresce com o meu estudo" else "It grows with my study",
    })
    w:on("modify", function()
        w.panel:open()
    end)
    w.panel:on("animal", function(id: string)
        rmw.storage.set("animal", named(id).id)
        dress()
    end)
    w.panel:on("coat", function(id: string)
        rmw.storage.set("coat-" .. named(rmw.storage.get("animal")).id, id)
        dress()
    end)
    w.panel:on("moved", function(part: number)
        rmw.storage.set("room", math.floor(LEAST + math.clamp(part, 0, 1) * (MOST - LEAST) + 0.5))
        dress()
    end)
    w.panel:on("grow", function(on: boolean)
        rmw.storage.set("grows", on)
        dress()
    end)
    w:onclose(function()
        widgets[w.id] = nil
    end)
    dress()
    w:every(3200, act)
end)

-- It is looked at again when it may have grown, and as the panel says how much is missing.
local told = -1
rmw.on("study", function(study: RmwStudy)
    local minutes = study.total // 60
    if minutes ~= told then
        told = minutes
        dress()
    end
end)
