-- The quarry isn't in the landmarks list: this is a spot saved in game (where you stood, feet 1 m lower).
chaos.effect{
    name = "Teleport to the Quarry",
    category = "Teleport",
    metaCategory = "Harmless",
    type = "instant",
    weight = 1,
    desc = "You're taken to the quarry.",
    start = function() ChaosVI.go({name = "the Quarry", x = -4168.17, y = -1226.94, z = 15.87}) end,
}
