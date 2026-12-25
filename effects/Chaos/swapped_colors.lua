-- Permutes red, green, and blue channels across the screen.
chaos.effect{
    name = "Swapped Colors",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Rotates and swaps the red, green, and blue color channels.",
    start = function() chaos.screenFx("swapped_colors", true) end,
    tick = function() chaos.screenFx("swapped_colors", true) end,
    stop = function() chaos.screenFx("swapped_colors", false) end,
}
