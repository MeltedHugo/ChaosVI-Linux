-- Over-the-top ENB contrast & saturation boost via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "4K RTX Realistic ENB Simulator",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Hyper-contrasty photorealistic reshade preset.",
    start = function() chaos.screenFx("rtx_enb", true) end,
    tick = function() chaos.screenFx("rtx_enb", true) end,
    stop = function() chaos.screenFx("rtx_enb", false) end,
}
