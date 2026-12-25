-- The place is in _teleports.lua.
chaos.effect{
    name = "Teleport to Dawson Dam",
    category = "Teleport",
    metaCategory = "Harmless",
    type = "instant",
    weight = 1,
    desc = "You're taken to Dawson Dam.",
    start = function() ChaosVI.go(ChaosVI.placeByKey.dam) end,
}
