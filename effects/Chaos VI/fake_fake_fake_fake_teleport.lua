-- How the fakes work is in _teleports.lua (ChaosVI.fake).
chaos.effect{
    name = "Fake Fake Fake Fake Teleport",
    category = "Teleport",
    type = "instant",
    desc = "There, back, there, back... and there for real this time. Probably.",
    start = function() ChaosVI.fake(4) end,
}
