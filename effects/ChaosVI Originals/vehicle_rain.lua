chaos.effect{
    name = "Vehicle Rain",
    category = "Vehicles",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "Vehicles of every kind fall from the sky around you, each in a random version (police, taxi, liveries...).",
    start = function() chaos.rain("vehicles") end,
    stop = function() chaos.stopRain("vehicles") end,
}
