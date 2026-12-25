chaos.effect{
    name = "Spawn Police",
    category = "Peds",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "A cop or two appear right next to you, and they're after you.",
    start = function() chaos.spawnHostiles("police") end,
}
