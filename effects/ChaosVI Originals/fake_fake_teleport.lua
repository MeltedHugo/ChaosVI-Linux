-- How the fakes work is in _teleports.lua (ChaosVI.fake).
chaos.effect{
    name = "Fake Fake Teleport",
    category = "Teleport",
    metaCategory = "Difficult",
    type = "instant",
    weight = 2,
    desc = "A fake teleport that sends you back... then takes you there for real.",
    start = function() ChaosVI.fake(2) end,
}
