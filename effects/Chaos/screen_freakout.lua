-- Heavy chromatic RGB splitting, scanline tears, and chaotic jitter.
chaos.effect{
    name = "Screen Freakout",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "RGB color splitting, scanline tears, and chaotic screen jitter.",
    start = function() chaos.screenFx("screen_freakout", true) end,
    tick = function() chaos.screenFx("screen_freakout", true) end,
    stop = function() chaos.screenFx("screen_freakout", false) end,
}
