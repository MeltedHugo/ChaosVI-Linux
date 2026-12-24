-- Freezes your current vehicle in place for 5 seconds, then cleanly releases it.
local frozenVeh, startAt, expired = nil, 0, false

local function unfreeze()
    if frozenVeh and frozenVeh:exists() then ENTITY.FREEZE_ENTITY_POSITION(frozenVeh, false) end
    frozenVeh = nil
end

chaos.effect{
    name = "Freeze Car",
    category = "Vehicles",
    type = "short",
    desc = "Your vehicle freezes completely in place for 5 seconds.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function()
        unfreeze()
        startAt, expired = chaos.now(), false
        local v = chaos.vehicle()
        if v and v:exists() then
            frozenVeh = v
            ENTITY.FREEZE_ENTITY_POSITION(v, true)
        end
    end,
    tick = function()
        if expired then return end
        if chaos.now() - startAt >= 5.0 then
            expired = true
            unfreeze()
            return
        end
        local v = chaos.vehicle()
        if frozenVeh and frozenVeh ~= v then unfreeze() end
        if v and v:exists() then
            frozenVeh = v
            ENTITY.FREEZE_ENTITY_POSITION(v, true)
        end
    end,
    stop = unfreeze,
}
