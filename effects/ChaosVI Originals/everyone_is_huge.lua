chaos.effect{
    name = "Everyone Is Huge",
    category = "Peds",
    metaCategory = "Harmless",
    type = "long",
    desc = "Everyone grows to twice their size, you included.",
    start = function() chaos.everyoneSize(2.0) end,
    stop = function() chaos.everyoneSize(nil) end,
}
