-- Flips the rendered screen upside down via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Flip Screen",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Everything on your screen is upside down.",
    start = function() chaos.screenFx("flip_screen", true) end,
    tick = function() chaos.screenFx("flip_screen", true) end,
    stop = function() chaos.screenFx("flip_screen", false) end,
}
