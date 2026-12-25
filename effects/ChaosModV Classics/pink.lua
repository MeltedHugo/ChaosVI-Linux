-- Vibrant hot-pink screen tint via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Pink",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Everything turns aggressively pink.",
    start = function() chaos.screenFx("pink", true) end,
    tick = function() chaos.screenFx("pink", true) end,
    stop = function() chaos.screenFx("pink", false) end,
}
