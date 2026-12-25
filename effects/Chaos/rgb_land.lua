-- Applies animated RGB sine-wave tinting across the screen via the Vulkan compute shader.
chaos.effect{
    name = "RGB Land",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Tints the world with animated RGB sine waves.",
    start = function() chaos.screenFx("rgb_land", true) end,
    tick = function() chaos.screenFx("rgb_land", true) end,
    stop = function() chaos.screenFx("rgb_land", false) end,
}
