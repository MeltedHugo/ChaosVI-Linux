-- Rewinds the in-game calendar date backward by 1 day.
chaos.effect{
    name = "Reverse Game Clock by a Day",
    category = "Time",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Rewinds the calendar back by one in-game day.",
    start = function()
        local d = CLOCK.GET_CLOCK_DAY_OF_MONTH()
        local m = CLOCK.GET_CLOCK_MONTH()
        local y = CLOCK.GET_CLOCK_YEAR()
        if d > 1 then
            CLOCK.SET_CLOCK_DATE(d - 1, m, y)
        elseif m > 1 then
            CLOCK.SET_CLOCK_DATE(28, m - 1, y)
        else
            CLOCK.SET_CLOCK_DATE(28, m, math.max(1970, y - 1))
        end
    end,
}
