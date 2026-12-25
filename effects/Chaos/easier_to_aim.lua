-- Stretches the center 4:3 image horizontally across the screen via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "\"It's easier to aim\", they said",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "4:3 stretched resolution for maximum competitive focus.",
    start = function() chaos.screenFx("stretch_43", true) end,
    tick = function() chaos.screenFx("stretch_43", true) end,
    stop = function() chaos.screenFx("stretch_43", false) end,
}
