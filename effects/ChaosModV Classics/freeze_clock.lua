-- Freezes the time-of-day clock while active; resumes cleanly on stop.
chaos.effect{
    name = "Freeze Clock",
    category = "Time",
    metaCategory = "Harmless",
    type = "long",
    desc = "The time of day freezes in place.",
    start = function() CLOCK.PAUSE_CLOCK(true, false) end,
    tick = function() CLOCK.PAUSE_CLOCK(true, false) end,
    stop = function() CLOCK.PAUSE_CLOCK(false, false) end,
}
