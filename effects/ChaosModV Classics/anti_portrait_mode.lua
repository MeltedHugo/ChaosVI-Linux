-- Crops the screen into an ultra-wide horizontal strip via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Anti-Portrait Mode",
    category = "World",
    type = "short",
    desc = "Good luck uploading this vertically.",
    start = function() chaos.screenFx("anti_portrait", true) end,
    tick = function() chaos.screenFx("anti_portrait", true) end,
    stop = function() chaos.screenFx("anti_portrait", false) end,
}
