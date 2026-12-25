-- The place is in _teleports.lua.
chaos.effect{
    name = "Teleport to Wild Hog Point",
    category = "Teleport",
    metaCategory = "Harmless",
    type = "instant",
    desc = "You're taken to Wild Hog Point.",
    start = function() ChaosVI.go(ChaosVI.placeByKey.wildhog) end,
}
