-- Green night-vision goggle shader via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Night Vision",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Bright green night-vision goggles mode.",
    start = function() chaos.screenFx("night_vision", true) end,
    tick = function() chaos.screenFx("night_vision", true) end,
    stop = function() chaos.screenFx("night_vision", false) end,
}
