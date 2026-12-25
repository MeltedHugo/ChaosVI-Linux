-- Advances the in-game clock forward by 24 hours.
chaos.effect{
    name = "Forward Game Clock by a Day",
    category = "Time",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Skips forward by one in-game day.",
    start = function() CLOCK.ADD_TO_CLOCK_TIME(24, 0, 0) end,
}
