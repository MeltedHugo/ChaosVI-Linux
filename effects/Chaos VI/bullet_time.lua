chaos.effect{
    name = "Bullet Time",
    category = "Time",
    type = "short",
    desc = "The game runs at a quarter speed.",
    tick = function() MISC.SET_TIME_SCALE(0.25) end,
    stop = function() MISC.SET_TIME_SCALE(1.0) end,
}
