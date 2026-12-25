-- chaos.gravity does the work: vehicles near you lose the game's gravity and get a share of it back as a push down
-- every frame, and on foot a jump or a fall becomes a flight at that share, with a safe landing.
chaos.effect{
    name = "Low Gravity",
    category = "World",
    metaCategory = "Annoying",
    type = "long",
    desc = "A quarter of normal gravity: huge jumps, slow falls, floaty cars.",
    start = function() chaos.gravity(0.25) end,
    stop = function() chaos.gravity(1) end,
}
