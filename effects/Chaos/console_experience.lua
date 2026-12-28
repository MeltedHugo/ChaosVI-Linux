-- Caps game frame pacing to 20 FPS and simulates 720p resolution for that classic console experience.
chaos.effect{
    name = "Console Experience",
    category = "World",
    metaCategory = "Annoying",
    type = "short",
    conflict = "fps_limit",
    desc = "The way this was meant to be played.",
    start = function()
        chaos.fpsLimit(20)
        chaos.screenFx("console_720p", true)
    end,
    tick = function()
        chaos.fpsLimit(20)
        chaos.screenFx("console_720p", true)
    end,
    stop = function()
        chaos.fpsLimit(0)
        chaos.screenFx("console_720p", false)
    end,
}
