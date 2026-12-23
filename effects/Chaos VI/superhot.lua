-- Full speed while you (or your vehicle) move faster than 1 m/s, a fifth when you don't, eased in between.
local scale = 1.0

chaos.effect{
    name = "Superhot",
    category = "Time",
    type = "long",
    desc = "Time only moves when you move.",
    start = function() scale = 1.0 end,
    tick = function(dt)
        local want = ENTITY.GET_ENTITY_SPEED(chaos.mover()) > 1.0 and 1.0 or 0.2
        scale = scale + (want - scale) * math.min(1.0, dt * 6)
        MISC.SET_TIME_SCALE(scale)
    end,
    stop = function() MISC.SET_TIME_SCALE(1.0) end,
}
