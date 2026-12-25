-- Vehicles within 80 m (up to 40, not mission ones) are locked; checked twice a second. Unlocked again at the end.
local locked, nextScan = {}, 0

chaos.effect{
    name = "Lock All Vehicles",
    category = "Vehicles",
    metaCategory = "Annoying",
    type = "long",
    desc = "Every vehicle around you is locked: no stealing.",
    start = function() locked, nextScan = {}, 0 end,
    tick = function()
        if chaos.now() < nextScan then return end
        nextScan = chaos.now() + 0.5
        local mine = chaos.vehicle()
        for _, v in ipairs(chaos.nearbyVehicles(80, 40)) do
            local key = tostring(v)
            if not locked[key] and v:exists() and v ~= mine and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
                VEHICLE.SET_VEHICLE_DOORS_LOCKED(v, 2)
                locked[key] = v
            end
        end
    end,
    stop = function()
        for _, v in pairs(locked) do
            if v:exists() then VEHICLE.SET_VEHICLE_DOORS_LOCKED(v, 1) end
        end
        locked = {}
    end,
}
