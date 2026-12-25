chaos.effect{
    name = "Randomize Loadout",
    category = "Player",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Your weapons are swapped for a random set: at least one, some places left empty.",
    start = function() chaos.randomLoadout() end,
}
