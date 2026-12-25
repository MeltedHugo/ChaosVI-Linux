-- Smoothly cycles all screen hues via the Vulkan compute shader.
chaos.effect{
    name = "Hue Shift",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Continuously cycles every color hue across the screen.",
    start = function() chaos.screenFx("hue_shift", true) end,
    tick = function() chaos.screenFx("hue_shift", true) end,
    stop = function() chaos.screenFx("hue_shift", false) end,
}
