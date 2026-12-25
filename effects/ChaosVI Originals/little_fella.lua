chaos.effect{
    name = "Little Fella",
    category = "Player",
    metaCategory = "Harmless",
    type = "long",
    desc = "You shrink to half your size.",
    start = function() chaos.playerSize(0.5) end,
    stop = function() chaos.playerSize(nil) end,
}
