chaos.effect{
    name = "Animal Planet",
    category = "Player",
    metaCategory = "Annoying",
    type = "long",
    desc = "You become a random animal (a water one if you're swimming) until it runs out, then yourself again. In a vehicle you land on its roof.",
    start = function() chaos.changeBody("animal") end,
    stop = function() chaos.restoreBody("animal") end,
}
