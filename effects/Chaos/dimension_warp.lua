-- Folds horizontal coordinates modulo (0.5 - uv.x) via the Vulkan compute shader.
chaos.effect{
    name = "Dimension Warp",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Warps and folds horizontal screen coordinates into repeating strips.",
    start = function() chaos.screenFx("dim_warp", true) end,
    tick = function() chaos.screenFx("dim_warp", true) end,
    stop = function() chaos.screenFx("dim_warp", false) end,
}
