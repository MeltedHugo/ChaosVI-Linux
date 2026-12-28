-- Expands ocean water coverage across the full map and slowly raises the global sea level to 0.5 m above the
-- player's foot level at trigger time (without moving if the player changes elevation afterward), then snaps
-- immediately back to default sea level and coverage when stopped.
local rampSecs = 16.0
local elapsed, startOffset, targetOffset = 0.0, 0.0, 0.5

chaos.effect{
    name = "Climate Change",
    category = "World",
    metaCategory = "Annoying",
    type = "long",
    conflict = "water_level",
    desc = "Floods the entire map and slowly raises water to knee-deep where you stood; snaps back when it ends.",
    start = function()
        elapsed, startOffset, targetOffset = 0.0, 0.0, 0.5
        local _, baseZ = chaos.fullWater(true)
        local me = chaos.player()
        if me and me:exists() then
            local pos = chaos.coords(me)
            local gz = chaos.groundZ(pos)
            local footZ = (gz and math.abs(pos.z - gz) < 3.5) and gz or (pos.z - 1.0)
            local relFoot = footZ - (baseZ or 0.0)
            startOffset = math.max(0.0, relFoot - 5.0)
            targetOffset = math.max(0.0, relFoot + 0.5)
        end
        WATER._SET_GLOBAL_WATER_HEIGHT_OFFSET(startOffset)
    end,
    tick = function(dt)
        elapsed = elapsed + math.min(math.max(dt or 0.0, 0.0), 0.25)
        local t = math.min(1.0, elapsed / rampSecs)
        local cur = startOffset + (targetOffset - startOffset) * t
        WATER._SET_GLOBAL_WATER_HEIGHT_OFFSET(cur)
    end,
    stop = function()
        WATER._SET_GLOBAL_WATER_HEIGHT_OFFSET(0.0)
        chaos.fullWater(false)
        elapsed, startOffset, targetOffset = 0.0, 0.0, 0.0
    end,
}
