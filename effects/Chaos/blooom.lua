-- Heavy highlight bloom shader via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "BLOOOOOM",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Recorded in 2008 racing game bloom.",
    start = function() chaos.screenFx("blooom", true) end,
    tick = function() chaos.screenFx("blooom", true) end,
    stop = function() chaos.screenFx("blooom", false) end,
}
