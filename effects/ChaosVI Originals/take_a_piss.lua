-- In a vehicle it stops and you get out first. Lucia, or an animal, becomes a man for it (the game's is a man's).

chaos.effect{
    name = "Take a Piss",
    category = "Player",
    metaCategory = "Annoying",
    type = "instant",
    desc = "You stop right where you are and take a leak. You can't move until you're done.",
    start = function() chaos.takeAPiss() end,
}
