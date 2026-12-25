-- Tiles the viewport into a 3x3 grid of miniature screens.
chaos.effect{
    name = "Tiled Screen",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Tiles the screen into a 3x3 miniature grid.",
    start = function() chaos.screenFx("tiled_screen", true) end,
    tick = function() chaos.screenFx("tiled_screen", true) end,
    stop = function() chaos.screenFx("tiled_screen", false) end,
}
