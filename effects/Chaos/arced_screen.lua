-- Warps the screen vertically across an inverted parabolic arc via the Vulkan compute shader.
chaos.effect{
    name = "Arced Screen",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Curves the screen downward into a warped arc.",
    start = function() chaos.screenFx("arc_screen", true) end,
    tick = function() chaos.screenFx("arc_screen", true) end,
    stop = function() chaos.screenFx("arc_screen", false) end,
}
