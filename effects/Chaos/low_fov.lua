-- Smooth 2x screen zoom via the Vulkan shader (no camera jitter or mouse lock).
chaos.effect{
    name = "Low FOV",
    category = "Player",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Zooms the view in 2x cleanly without glitching camera controls.",
    start = function() chaos.screenFx("low_fov", true) end,
    tick = function() chaos.screenFx("low_fov", true) end,
    stop = function() chaos.screenFx("low_fov", false) end,
}
