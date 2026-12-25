-- The place is in _teleports.lua.
chaos.effect{
    name = "Teleport to Buckskin Swamp",
    category = "Teleport",
    metaCategory = "Probably Deadly",
    type = "instant",
    weight = 1,
    desc = "You're dropped in Buckskin Swamp. Mind the gators.",
    start = function() ChaosVI.go(ChaosVI.placeByKey.swamp) end,
}
