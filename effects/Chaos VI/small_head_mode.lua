chaos.effect{
    name = "Small Head Mode",
    category = "Player",
    type = "long",
    desc = "Your head shrinks to a tiny pea.",
    start = function() chaos.setHead("small") end,
    stop = function() chaos.setHead(nil) end,
}
