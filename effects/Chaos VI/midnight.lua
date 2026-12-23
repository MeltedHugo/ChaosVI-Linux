chaos.effect{
    name = "Midnight",
    category = "Time",
    type = "instant",
    desc = "It's suddenly midnight.",
    start = function() CLOCK.SET_CLOCK_TIME(0, 0, 0, false) end,
}
