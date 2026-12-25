-- Fluctuates game speed randomly between slow-mo and 2x; always restores 1.0 on stop.
local nextChange, curScale = 0, 1.0

chaos.effect{
    name = "Random Game Speed",
    category = "Time",
    metaCategory = "Harmless",
    type = "short",
    desc = "Randomly speeds up and slows down time.",
    start = function()
        nextChange, curScale = 0, 1.0
    end,
    tick = function()
        local now = chaos.now()
        if now >= nextChange then
            nextChange = now + 1.2
            curScale = 0.35 + math.random() * 1.85
        end
        MISC.SET_TIME_SCALE(curScale)
    end,
    stop = function() MISC.SET_TIME_SCALE(1.0) end,
}
