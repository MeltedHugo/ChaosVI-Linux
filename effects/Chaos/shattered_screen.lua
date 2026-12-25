-- Cracks the screen into shifted Voronoi glass shards.
chaos.effect{
    name = "Shattered Screen",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Cracks the screen into shifted glass shards.",
    start = function() chaos.screenFx("shattered_screen", true) end,
    tick = function() chaos.screenFx("shattered_screen", true) end,
    stop = function() chaos.screenFx("shattered_screen", false) end,
}
