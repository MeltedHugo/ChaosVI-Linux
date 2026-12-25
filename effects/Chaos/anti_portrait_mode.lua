-- Inverse of Portrait Mode: blocks the center vertical strip with a black bar, leaving left and right sides visible.
chaos.effect{
    name = "Anti-Portrait Mode",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "A black vertical box blocks the center, leaving only left and right sides visible.",
    start = function() chaos.screenFx("anti_portrait", true) end,
    tick = function() chaos.screenFx("anti_portrait", true) end,
    stop = function() chaos.screenFx("anti_portrait", false) end,
}
