-- The place is in _teleports.lua.
chaos.effect{
    name = "Teleport to the Lighthouse",
    category = "Teleport",
    metaCategory = "Harmless",
    type = "instant",
    weight = 1,
    desc = "You're taken to the lighthouse in Lummox County.",
    start = function() ChaosVI.go(ChaosVI.placeByKey.lighthouse) end,
}
