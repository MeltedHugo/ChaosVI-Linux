chaos.effect{
    name = "1HP",
    category = "Player",
    type = "instant",
    desc = "Your health drops to 1: the next hit takes you down.",
    start = function() ENTITY.SET_ENTITY_HEALTH(chaos.player(), 1, nil, false, false) end,
}
