-- The time scale is held every frame while it runs, then set back to 1 once.
chaos.effect{
    name = "Slow Motion",
    category = "Time",
    metaCategory = "Harmless",
    type = "short",
    desc = "The game runs at half speed.",
    tick = function() MISC.SET_TIME_SCALE(0.5) end,
    stop = function() MISC.SET_TIME_SCALE(1.0) end,
}
