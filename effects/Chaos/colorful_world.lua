-- Sweeps animated rainbow color waves across the viewport via the Vulkan compute shader.
chaos.effect{
    name = "Colorful World",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Bathes the world in animated rainbow color waves.",
    start = function() chaos.screenFx("colorful_world", true) end,
    tick = function() chaos.screenFx("colorful_world", true) end,
    stop = function() chaos.screenFx("colorful_world", false) end,
}
