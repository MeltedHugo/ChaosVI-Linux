-- How the fakes work is in _teleports.lua (ChaosVI.fake).
chaos.effect{
    name = "Fake Teleport",
    category = "Teleport",
    metaCategory = "Annoying",
    type = "instant",
    desc = "Shows as a real teleport and takes you there; a few seconds later you're back where you were.",
    start = function() ChaosVI.fake(1) end,
}
