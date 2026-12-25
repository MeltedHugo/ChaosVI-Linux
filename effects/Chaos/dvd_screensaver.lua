-- Restricts clear visibility to a bouncing DVD-style rectangle via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "DVD Screensaver",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Hope the bouncing box hits the corner.",
    start = function() chaos.screenFx("dvd_screensaver", true) end,
    tick = function() chaos.screenFx("dvd_screensaver", true) end,
    stop = function() chaos.screenFx("dvd_screensaver", false) end,
}
