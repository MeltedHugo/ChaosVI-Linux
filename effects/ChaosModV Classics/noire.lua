-- High-contrast monochrome film noir shader via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Noire",
    category = "World",
    type = "short",
    desc = "Black and white detective film look.",
    start = function() chaos.screenFx("noire", true) end,
    tick = function() chaos.screenFx("noire", true) end,
    stop = function() chaos.screenFx("noire", false) end,
}
