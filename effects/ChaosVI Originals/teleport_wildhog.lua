-- The place is in _teleports.lua.
chaos.effect{
    name = "Teleport to Wild Hog Point",
    category = "Teleport",
    metaCategory = "Harmless",
    type = "instant",
    weight = 1,
    desc = "You're taken to Wild Hog Point.",
    start = function() ChaosVI.go(ChaosVI.placeByKey.wildhog) end,
}
