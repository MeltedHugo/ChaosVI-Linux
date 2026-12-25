-- Every 0.45 s, flaps doors 0-5 open and shut on nearby vehicles (yours included), shutting them on stop.
local nextFlap, open, touched = 0, false, {}

chaos.effect{
    name = "Flapping Traffic Doors",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "short",
    desc = "Every vehicle around you flaps its doors, hood and trunk like wings.",
    start = function() nextFlap, open, touched = 0, false, {} end,
    tick = function()
        local now = chaos.now()
        if now < nextFlap then return end
        nextFlap = now + 0.45
        open = not open
        local list = chaos.nearbyVehicles(70, 24)
        local mine = chaos.vehicle()
        if mine then list[#list + 1] = mine end
        for _, v in ipairs(list) do
            if v:exists() and (v == mine or not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v)) then
                touched[tostring(v)] = v
                for door = 0, 5 do
                    if open then VEHICLE.SET_VEHICLE_DOOR_OPEN(v, door, false, false)
                    else VEHICLE.SET_VEHICLE_DOOR_SHUT(v, door, false) end
                end
            end
        end
    end,
    stop = function()
        for _, v in pairs(touched) do
            if v:exists() then VEHICLE.SET_VEHICLE_DOORS_SHUT(v, false) end
        end
        touched = {}
    end,
}
