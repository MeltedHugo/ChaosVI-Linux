-- Side-by-side dual-eye stereo VR viewport split via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Real VR Experience",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Put on your cardboard headset.",
    start = function() chaos.screenFx("real_vr", true) end,
    tick = function() chaos.screenFx("real_vr", true) end,
    stop = function() chaos.screenFx("real_vr", false) end,
}
