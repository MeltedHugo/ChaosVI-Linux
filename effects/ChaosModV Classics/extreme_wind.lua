-- Cranks wind speed up to 80.0 with shifting wind direction, restored on stop.
local prevWind, nextApply, dir = nil, 0, 0

chaos.effect{
    name = "Extreme Wind",
    category = "Weather",
    type = "long",
    desc = "Gale-force winds whip across the city.",
    start = function()
        prevWind = MISC.GET_WIND_SPEED()
        nextApply, dir = 0, 0
        MISC.SET_WIND_SPEED(80.0)
    end,
    tick = function()
        local now = chaos.now()
        if now < nextApply then return end
        nextApply = now + 0.5
        dir = (dir + 0.4) % 6.283185
        MISC.SET_WIND_SPEED(80.0)
        MISC.SET_WIND_DIRECTION(dir)
    end,
    stop = function()
        MISC.SET_WIND_SPEED(prevWind or 1.0)
        prevWind = nil
    end,
}
