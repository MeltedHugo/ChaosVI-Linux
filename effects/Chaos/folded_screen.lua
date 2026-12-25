-- Folds the viewport into mirrored accordion strips via the Vulkan compute shader.
chaos.effect{
    name = "Folded Screen",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Folds the viewport into mirrored accordion panels.",
    start = function() chaos.screenFx("folded_screen", true) end,
    tick = function() chaos.screenFx("folded_screen", true) end,
    stop = function() chaos.screenFx("folded_screen", false) end,
}
