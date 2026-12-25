chaos.effect{
    name = "Ped Rain",
    category = "Peds",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "People of every kind fall from the sky around you: cops, gang members, tourists, story characters...",
    start = function() chaos.rain("peds") end,
    stop = function() chaos.stopRain("peds") end,
}
