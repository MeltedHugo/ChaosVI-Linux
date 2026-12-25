-- Meta effects run on their own timer and change Chaos VI's own (the Meta category is what makes them meta).

chaos.effect{
    name = "2x Chaos Speed (Meta)",
    category = "Meta",
    metaCategory = "Harmless",
    type = "meta",
    desc = "The timer to the next effect runs twice as fast.",
    start = function() chaos.setChaosSpeed(2) end,
    stop = function() chaos.setChaosSpeed(1) end,
}
