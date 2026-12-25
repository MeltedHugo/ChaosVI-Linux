chaos.effect{
    name = "Drunk",
    category = "Player",
    metaCategory = "Annoying",
    type = "long",
    desc = "You've had a few too many.",
    start = function() PED._SET_PED_DRUNKNESS(chaos.player(), true, 1.0) end,
    stop = function() PED._SET_PED_DRUNKNESS(chaos.player(), false, 0.0) end,
}
