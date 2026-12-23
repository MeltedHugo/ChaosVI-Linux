chaos.effect{
    name = "Huge Player",
    category = "Player",
    type = "long",
    desc = "You grow to twice your size.",
    start = function() chaos.playerSize(2.0) end,
    stop = function() chaos.playerSize(nil) end,
}
