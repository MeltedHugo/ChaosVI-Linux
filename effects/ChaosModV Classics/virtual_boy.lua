-- Red-and-black scanline monochrome shader via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Virtual Boy",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "1995 migraine simulator in glorious red and black.",
    start = function() chaos.screenFx("virtual_boy", true) end,
    tick = function() chaos.screenFx("virtual_boy", true) end,
    stop = function() chaos.screenFx("virtual_boy", false) end,
}
