chaos.effect{
    name = "Zero Gravity",
    category = "World",
    metaCategory = "Harmless",
    type = "short",
    desc = "Vehicles drift off the ground and a jump floats you away. You land safely.",
    start = function() chaos.gravity(0) end,
    stop = function() chaos.gravity(1) end,
}
