-- Freezes your current vehicle in place for 5 seconds, synced to the 5-second countdown bar.
local frozenVeh = nil

local function unfreeze()
    if frozenVeh and frozenVeh:exists() then ENTITY.FREEZE_ENTITY_POSITION(frozenVeh, false) end
    frozenVeh = nil
end

chaos.effect{
    name = "Freeze Car",
    category = "Vehicles",
    metaCategory = "Annoying",
    type = "short",
    duration = 5,
    desc = "Your vehicle freezes completely in place for 5 seconds.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function()
        unfreeze()
        local v = chaos.vehicle()
        if v and v:exists() then
            frozenVeh = v
            ENTITY.FREEZE_ENTITY_POSITION(v, true)
        end
    end,
    tick = function()
        if chaos.inCutscene() then unfreeze(); return end
        local v = chaos.vehicle()
        if frozenVeh and frozenVeh ~= v then unfreeze() end
        if v and v:exists() then
            frozenVeh = v
            ENTITY.FREEZE_ENTITY_POSITION(v, true)
        end
    end,
    stop = unfreeze,
}
