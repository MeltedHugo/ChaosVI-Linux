-- Inverts screen colors via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Negative",
    category = "World",
    type = "short",
    desc = "All colors are inverted like a photo negative.",
    start = function() chaos.screenFx("negative", true) end,
    tick = function() chaos.screenFx("negative", true) end,
    stop = function() chaos.screenFx("negative", false) end,
}
