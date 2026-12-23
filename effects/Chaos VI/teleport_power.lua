-- The place is in _teleports.lua.
chaos.effect{
    name = "Teleport to Tortoise Head Power Station",
    category = "Teleport",
    type = "instant",
    desc = "You're taken to Tortoise Head Power Station.",
    start = function() ChaosVI.go(ChaosVI.placeByKey.power) end,
}
