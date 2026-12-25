chaos.effect{
    name = "Random Outfit",
    category = "Player",
    metaCategory = "Harmless",
    type = "instant",
    desc = "You're dressed in a random outfit from the game's clothes: top, legs and shoes, maybe a jacket, hat or glasses.",
    start = function() chaos.randomOutfit() end,
}
