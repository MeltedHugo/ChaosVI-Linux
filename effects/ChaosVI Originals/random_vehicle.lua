-- The swap tries again for a while if it can't happen yet (a cutscene, say).

chaos.effect{
    name = "Random Vehicle",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "instant",
    desc = "The car you're in turns into a random other vehicle (any but trailers and trains) in a random version: you, your passengers and your speed carry over, and it starts without a key. On foot you get one where you are, and keep going in it.",
    start = function() chaos.swapVehicle() end,
}
