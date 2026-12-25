chaos.effect{
    name = "Locked In",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "You can't get out of your vehicle until it runs out: the doors lock and you're put back in if you leave.",
    start = function() chaos.lockIn(true) end,
    stop = function() chaos.lockIn(false) end,
}
