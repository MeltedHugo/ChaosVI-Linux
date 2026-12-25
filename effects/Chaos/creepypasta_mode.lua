-- Blood-red high-contrast vignette shader via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Creepypasta Mode",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Hyper-realistic blood vignette straight from 2011.",
    start = function() chaos.screenFx("creepypasta", true) end,
    tick = function() chaos.screenFx("creepypasta", true) end,
    stop = function() chaos.screenFx("creepypasta", false) end,
}
