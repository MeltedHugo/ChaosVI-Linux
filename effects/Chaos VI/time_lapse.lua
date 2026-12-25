-- The clock runs about 4 game hours a real second, moved on in steps of 5 game minutes or more.
local minutes = 0

chaos.effect{
    name = "Time Lapse",
    category = "Time",
    metaCategory = "Harmless",
    type = "short",
    desc = "The clock races: a whole day in seconds.",
    start = function() minutes = 0 end,
    tick = function(dt)
        minutes = minutes + dt * 240
        if minutes < 5 then return end
        local add = math.floor(minutes)
        minutes = minutes - add
        local m = (CLOCK.GET_CLOCK_HOURS() * 60 + CLOCK.GET_CLOCK_MINUTES() + add) % (24 * 60)
        CLOCK.SET_CLOCK_TIME(m // 60, m % 60, 0, false)
    end,
}
