-- Splits the viewport side-by-side like local split-screen co-op.
chaos.effect{
    name = "Local Co-op",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Splits the view into side-by-side duplicate screens.",
    start = function() chaos.screenFx("local_coop", true) end,
    tick = function() chaos.screenFx("local_coop", true) end,
    stop = function() chaos.screenFx("local_coop", false) end,
}
