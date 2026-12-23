-- Enables thermal vision (SET_SEETHROUGH) while active; turns it off cleanly on stop.
chaos.effect{
    name = "Thermal Vision",
    category = "World",
    type = "long",
    desc = "Heat-vision goggles mode.",
    start = function() GRAPHICS.SET_SEETHROUGH(true) end,
    tick = function() GRAPHICS.SET_SEETHROUGH(true) end,
    stop = function() GRAPHICS.SET_SEETHROUGH(false) end,
}
