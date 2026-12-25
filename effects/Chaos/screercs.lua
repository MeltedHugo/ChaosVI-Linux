-- Mirrors the left half of the screen onto the right half via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "ScreercS",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Symmetry mode: left half mirrored across the screen.",
    start = function() chaos.screenFx("screercs", true) end,
    tick = function() chaos.screenFx("screercs", true) end,
    stop = function() chaos.screenFx("screercs", false) end,
}
