-- The place is in _teleports.lua.
chaos.effect{
    name = "Teleport to Mile Zero Air Station",
    category = "Teleport",
    metaCategory = "Probably Deadly",
    type = "instant",
    weight = 1,
    desc = "You're taken to Mile Zero Air Station.",
    start = function() ChaosVI.go(ChaosVI.placeByKey.airbase) end,
}
