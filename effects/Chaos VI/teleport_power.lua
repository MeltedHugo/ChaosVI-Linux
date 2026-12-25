-- The place is in _teleports.lua.
chaos.effect{
    name = "Teleport to Tortoise Head Power Station",
    category = "Teleport",
    metaCategory = "Probably Deadly",
    type = "instant",
    weight = 1,
    desc = "You're taken to Tortoise Head Power Station.",
    start = function() ChaosVI.go(ChaosVI.placeByKey.power) end,
}
