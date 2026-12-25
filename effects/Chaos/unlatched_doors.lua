-- Unlatches doors 0-5 on your vehicle and nearby traffic so they swing freely with movement; re-latches on stop.
local nextScan, touched = 0, {}

chaos.effect{
    name = "Unlatched Doors",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "long",
    desc = "All vehicle doors are unlatched and swing loose as cars turn and brake.",
    start = function() nextScan, touched = 0, {} end,
    tick = function()
        local now = chaos.now()
        if now < nextScan then return end
        nextScan = now + 0.5
        local list = chaos.nearbyVehicles(70, 24)
        local mine = chaos.vehicle()
        if mine then list[#list + 1] = mine end
        for _, v in ipairs(list) do
            if v:exists() and (v == mine or not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v)) then
                touched[tostring(v)] = v
                for door = 0, 5 do VEHICLE.SET_VEHICLE_DOOR_LATCHED(v, door, false, true, true) end
            end
        end
    end,
    stop = function()
        for _, v in pairs(touched) do
            if v:exists() then
                for door = 0, 5 do VEHICLE.SET_VEHICLE_DOOR_LATCHED(v, door, true, true, true) end
                VEHICLE.SET_VEHICLE_DOORS_SHUT(v, false)
            end
        end
        touched = {}
    end,
}
