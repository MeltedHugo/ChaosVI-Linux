-- The place is in _teleports.lua.
chaos.effect{
    name = "Teleport to Allied Crystal Stadium",
    category = "Teleport",
    metaCategory = "Harmless",
    type = "instant",
    weight = 1,
    desc = "You're taken to Allied Crystal Stadium.",
    start = function() ChaosVI.go(ChaosVI.placeByKey.stadium) end,
}
