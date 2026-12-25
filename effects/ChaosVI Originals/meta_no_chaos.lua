chaos.effect{
    name = "No Chaos (Meta)",
    category = "Meta",
    metaCategory = "Harmless",
    type = "meta",
    desc = "The timer stops and every effect ends; nothing starts until it's over. Enjoy the quiet.",
    start = function() chaos.noChaos(true) end,
    stop = function() chaos.noChaos(false) end,
}
