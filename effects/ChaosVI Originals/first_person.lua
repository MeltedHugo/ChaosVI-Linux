chaos.effect{
    name = "First Person",
    category = "Player",
    metaCategory = "Harmless",
    type = "short",
    desc = "The camera goes into first person until it runs out.",
    start = function() chaos.firstPerson(true) end,
    stop = function() chaos.firstPerson(false) end,
}
