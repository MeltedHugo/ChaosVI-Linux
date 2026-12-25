-- Pixelates the rendered screen via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Low Res Gaming",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Drops your effective resolution to chunky 90p blocks.",
    start = function() chaos.screenFx("low_res", true) end,
    tick = function() chaos.screenFx("low_res", true) end,
    stop = function() chaos.screenFx("low_res", false) end,
}
