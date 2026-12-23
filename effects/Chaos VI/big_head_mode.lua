chaos.effect{
    name = "Big Head Mode",
    category = "Player",
    type = "long",
    desc = "Your head grows to cartoon size.",
    start = function() chaos.setHead("big") end,
    stop = function() chaos.setHead(nil) end,
}
