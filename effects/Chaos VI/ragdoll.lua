chaos.effect{
    name = "Ragdoll",
    category = "Player",
    metaCategory = "Annoying",
    type = "instant",
    desc = "You fall over for a few seconds.",
    start = function() chaos.knockOut(4.0) end,
}
