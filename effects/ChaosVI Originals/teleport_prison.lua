-- The place is in _teleports.lua.
chaos.effect{
    name = "Teleport to Leonida State Prison",
    category = "Teleport",
    metaCategory = "Probably Deadly",
    type = "instant",
    weight = 1,
    desc = "You're taken to Leonida State Prison.",
    start = function() ChaosVI.go(ChaosVI.placeByKey.prison) end,
}
