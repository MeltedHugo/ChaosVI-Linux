-- How it works is in _crowd.lua.
chaos.effect{
    name = "Everyone Hates You",
    category = "Peds",
    metaCategory = "Probably Deadly",
    type = "long",
    desc = "Everyone nearby comes at you with their fists.",
    start = function() ChaosVI.crowdStart(true) end,
    tick = function() ChaosVI.crowdTick() end,
    stop = function() ChaosVI.crowdStop() end,
}
