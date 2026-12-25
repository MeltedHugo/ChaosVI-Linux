-- Continuously rotates the viewport 360 degrees via the Vulkan compute shader.
chaos.effect{
    name = "Auto-Rotate Screen",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Continuously spins the entire screen 360 degrees.",
    start = function() chaos.screenFx("auto_rotate_screen", true) end,
    tick = function() chaos.screenFx("auto_rotate_screen", true) end,
    stop = function() chaos.screenFx("auto_rotate_screen", false) end,
}
