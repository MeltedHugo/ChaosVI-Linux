chaos.effect{
    name = "5x Chaos Speed (Meta)",
    category = "Meta",
    metaCategory = "Harmless",
    type = "meta",
    desc = "The timer to the next effect runs five times as fast.",
    start = function() chaos.setChaosSpeed(5) end,
    stop = function() chaos.setChaosSpeed(1) end,
}
