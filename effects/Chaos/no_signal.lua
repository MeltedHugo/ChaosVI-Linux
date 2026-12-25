-- Overlays animated TV static snow and horizontal sync glitches via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "No Signal",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Heavy TV static noise across the whole screen.",
    start = function() chaos.screenFx("no_signal", true) end,
    tick = function() chaos.screenFx("no_signal", true) end,
    stop = function() chaos.screenFx("no_signal", false) end,
}
