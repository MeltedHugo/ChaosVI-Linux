-- Mirrors the right half of the screen onto the left half via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "FuuF",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Symmetry mode: right half mirrored across the screen.",
    start = function() chaos.screenFx("fuuf", true) end,
    tick = function() chaos.screenFx("fuuf", true) end,
    stop = function() chaos.screenFx("fuuf", false) end,
}
