chaos.effect{
    name = "Fake Crash",
    category = "Time",
    metaCategory = "Annoying",
    type = "instant",
    desc = "The game freezes, stutters, turns into a slideshow or crawls to a stop... then carries on.",
    start = function() chaos.fakeCrash() end,
}
