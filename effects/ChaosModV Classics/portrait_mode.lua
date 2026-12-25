-- Crops the screen into a narrow 9:16 portrait strip via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Portrait Mode",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Ready for vertical short-form uploads.",
    start = function() chaos.screenFx("portrait", true) end,
    tick = function() chaos.screenFx("portrait", true) end,
    stop = function() chaos.screenFx("portrait", false) end,
}
