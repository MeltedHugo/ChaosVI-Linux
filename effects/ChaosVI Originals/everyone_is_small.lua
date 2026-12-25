chaos.effect{
    name = "Everyone Is Small",
    category = "Peds",
    metaCategory = "Harmless",
    type = "long",
    desc = "Everyone shrinks to half size, you included.",
    start = function() chaos.everyoneSize(0.5) end,
    stop = function() chaos.everyoneSize(nil) end,
}
