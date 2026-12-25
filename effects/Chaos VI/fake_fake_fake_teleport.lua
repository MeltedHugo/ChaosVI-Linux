-- How the fakes work is in _teleports.lua (ChaosVI.fake).
chaos.effect{
    name = "Fake Fake Fake Teleport",
    category = "Teleport",
    metaCategory = "Annoying",
    type = "instant",
    desc = "There, back, there for real... and back again.",
    start = function() ChaosVI.fake(3) end,
}
