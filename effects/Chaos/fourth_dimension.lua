-- Resamples horizontal coordinates using the red channel intensity via the Vulkan compute shader.
chaos.effect{
    name = "Fourth Dimension",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Drives horizontal screen coordinates from the red channel.",
    start = function() chaos.screenFx("fourth_dimension", true) end,
    tick = function() chaos.screenFx("fourth_dimension", true) end,
    stop = function() chaos.screenFx("fourth_dimension", false) end,
}
