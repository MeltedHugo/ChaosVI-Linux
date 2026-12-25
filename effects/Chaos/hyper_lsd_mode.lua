-- Fast rainbow hue-cycling + wavy UV screen distortion via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Hyper LSD Mode",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Reality melts into high-speed rainbow waves.",
    start = function() chaos.screenFx("hyper_lsd", true) end,
    tick = function() chaos.screenFx("hyper_lsd", true) end,
    stop = function() chaos.screenFx("hyper_lsd", false) end,
}
