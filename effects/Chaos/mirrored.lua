-- Mirrors the rendered screen horizontally via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Mirrored",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Left is right and right is left.",
    start = function() chaos.screenFx("mirrored", true) end,
    tick = function() chaos.screenFx("mirrored", true) end,
    stop = function() chaos.screenFx("mirrored", false) end,
}
