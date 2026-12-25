chaos.effect{
    name = "Animal Rain",
    category = "Peds",
    metaCategory = "Harmless",
    type = "short",
    desc = "Animals of every kind fall from the sky around you: gators, sharks, flamingos, frogs...",
    start = function() chaos.rain("animals") end,
    stop = function() chaos.stopRain("animals") end,
}
