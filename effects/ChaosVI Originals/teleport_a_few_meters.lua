chaos.effect{
    name = "Teleport a Few Meters",
    category = "Teleport",
    metaCategory = "Annoying",
    type = "instant",
    desc = "You blink a couple of metres away.",
    start = function() ChaosVI.hop(2, 5) end,
}
