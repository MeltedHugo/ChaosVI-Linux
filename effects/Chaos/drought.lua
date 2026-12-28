-- Drains ocean, lakes, and ponds by clearing WaterMgr spatial grid cells and lowering the global ocean height
-- offset well below seabed level; restores immediately on stop.
chaos.effect{
    name = "Drought",
    category = "World",
    metaCategory = "Harmless",
    type = "long",
    conflict = "water_level",
    desc = "Removes all ocean, lake, and pond water until the effect ends.",
    start = function()
        chaos.noWater(true)
        WATER._SET_GLOBAL_WATER_HEIGHT_OFFSET(-500.0)
    end,
    tick = function() WATER._SET_GLOBAL_WATER_HEIGHT_OFFSET(-500.0) end,
    stop = function()
        WATER._SET_GLOBAL_WATER_HEIGHT_OFFSET(0.0)
        chaos.noWater(false)
    end,
}
