chaos.effect{
    name = "High Noon",
    category = "Time",
    metaCategory = "Harmless",
    type = "instant",
    desc = "It's suddenly noon.",
    start = function() CLOCK.SET_CLOCK_TIME(12, 0, 0, false) end,
}
