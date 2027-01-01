--!strict
-- What the creature does next: a walk to somewhere else, or a while sitting.

local function live(w: RmwWidget)
    local at = 0.5
    local steps = 0
    local function act()
        -- Most of the time it just sits there, and costs nothing.
        local whim = math.random()
        if whim < 0.14 then
            local goal = math.random()
            if math.abs(goal - at) < 0.3 then
                goal = if at < 0.5 then math.min(1, at + 0.45) else math.max(0, at - 0.45)
            end
            steps += 36
            w:set({ act = if goal > at then 1 else 2, goal = goal, steps = steps })
            at = goal
        elseif whim < 0.24 then
            steps += 12
            w:set({ act = 0, steps = steps })
        end
    end
    w:set({ room = w.config.room })
    act()
    w:every(3200, act)
end

rmw.widget(live)
