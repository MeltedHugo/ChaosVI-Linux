-- Turns nearby traffic invisible while keeping drivers/passengers visible floating in mid-air, and disables collisions.
local touched, logged = {}, false

local function setNoCollision(target, v, persistentNoCol)
    if not target or not v or not target:exists() or not v:exists() then return end
    -- In RAGE SET_ENTITY_NO_COLLISION_ENTITY(e1, e2, thisFrameOnly): false disables collision persistently until reset.
    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(target, v, not persistentNoCol)
    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(v, target, not persistentNoCol)
end

local function keepOccupantsVisible(v)
    local maxPass = VEHICLE.GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v)
    local driver = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, -1)
    if driver and driver:exists() then ENTITY.SET_ENTITY_VISIBLE(driver, true) end
    for seat = 0, math.min(maxPass or 6, 8) do
        local p = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, seat)
        if p and p:exists() then ENTITY.SET_ENTITY_VISIBLE(p, true) end
    end
end

local function restoreEntry(entry)
    local v, player, veh = entry.v, entry.player, entry.veh
    if v and v:exists() then
        ENTITY.SET_ENTITY_VISIBLE(v, true)
        keepOccupantsVisible(v)
        setNoCollision(player, v, false)
        setNoCollision(veh, v, false)
    end
end

chaos.effect{
    name = "Ghost Vehicles",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "short",
    desc = "Traffic turns invisible (floating passengers) and passes straight through you.",
    start = function() touched, logged = {}, false end,
    tick = function()
        local me = chaos.player()
        local mine = chaos.vehicle()
        local list = chaos.vehiclesWide(80, 48)
        for _, v in ipairs(list) do
            if v ~= mine and v:exists() then
                local k = tostring(v)
                local e = touched[k]
                if not e then
                    e = {v = v, player = me, veh = mine}
                    touched[k] = e
                else
                    if e.veh and e.veh ~= mine then setNoCollision(e.veh, v, false) end
                    e.player, e.veh = me, mine
                end
                ENTITY.SET_ENTITY_VISIBLE(v, false)
                keepOccupantsVisible(v)
                setNoCollision(me, v, true)
                if mine and mine:exists() then setNoCollision(mine, v, true) end
                if not logged then
                    local drv = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, -1)
                    if drv and drv:exists() then
                        logged = true
                        chaos.log(string.format("Ghost Vehicles: vehVis=%s drvVis=%s",
                            tostring(ENTITY.IS_ENTITY_VISIBLE(v)), tostring(ENTITY.IS_ENTITY_VISIBLE(drv))))
                    end
                end
            end
        end
    end,
    stop = function()
        for _, entry in pairs(touched) do restoreEntry(entry) end
        touched = {}
    end,
}
