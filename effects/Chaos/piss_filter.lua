-- Classic late-2000s yellow-brown screen tint via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Piss Filter",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "2008 racing game color grading.",
    start = function() chaos.screenFx("piss_filter", true) end,
    tick = function() chaos.screenFx("piss_filter", true) end,
    stop = function() chaos.screenFx("piss_filter", false) end,
}
