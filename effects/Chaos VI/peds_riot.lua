-- How it works is in _crowd.lua.
chaos.effect{
    name = "Peds Riot",
    category = "Peds",
    metaCategory = "Certainly Deadly",
    type = "long",
    desc = "Every NPC within about 120 m gets a random set of weapons and fights the nearest other one, and you.",
    start = function() ChaosVI.crowdStart(false) end,
    tick = function() ChaosVI.crowdTick() end,
    stop = function() ChaosVI.crowdStop() end,
}
