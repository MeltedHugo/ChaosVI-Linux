-- Cranks wind speed up to 15.0 and restores the previous wind speed on stop.
local prevWind = nil

chaos.effect{
    name = "Extreme Wind",
    category = "Weather",
    type = "long",
    desc = "Gale-force winds whip across the city.",
    start = function()
        prevWind = MISC.GET_WIND_SPEED()
        MISC.SET_WIND_SPEED(15.0)
    end,
    stop = function()
        MISC.SET_WIND_SPEED(prevWind or 1.0)
        prevWind = nil
    end,
}
