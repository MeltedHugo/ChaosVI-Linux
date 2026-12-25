chaos.effect{
    name = "0.5x Chaos Speed (Meta)",
    category = "Meta",
    metaCategory = "Harmless",
    type = "meta",
    desc = "The timer to the next effect runs at half speed.",
    start = function() chaos.setChaosSpeed(0.5) end,
    stop = function() chaos.setChaosSpeed(1) end,
}
