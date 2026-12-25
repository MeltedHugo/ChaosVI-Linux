-- Smooth hue-cycling psychedelic screen shader via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "LSD Trip",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Psychedelic shifting rainbow colors.",
    start = function() chaos.screenFx("lsd_trip", true) end,
    tick = function() chaos.screenFx("lsd_trip", true) end,
    stop = function() chaos.screenFx("lsd_trip", false) end,
}
