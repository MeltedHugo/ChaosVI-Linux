-- Heavily pixelates the rendered screen via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Very Low Res Gaming",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Drops your effective resolution to giant 38p blocks.",
    start = function() chaos.screenFx("very_low_res", true) end,
    tick = function() chaos.screenFx("very_low_res", true) end,
    stop = function() chaos.screenFx("very_low_res", false) end,
}
