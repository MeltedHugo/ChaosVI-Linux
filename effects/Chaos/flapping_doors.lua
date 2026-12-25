-- Alternates opening and shutting doors 0-5 on your vehicle every 0.35 s, closing them on exit or stop.
local nextFlap, open, lastVeh = 0, false, nil

local function shut(v)
    if v and v:exists() then VEHICLE.SET_VEHICLE_DOORS_SHUT(v, false) end
end

chaos.effect{
    name = "Flapping Doors",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "short",
    desc = "Your vehicle's doors, hood and trunk keep flapping open and shut.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() nextFlap, open, lastVeh = 0, false, nil end,
    tick = function()
        local v = chaos.vehicle()
        if lastVeh and lastVeh ~= v then shut(lastVeh) end
        lastVeh = v
        if not v or not v:exists() then return end
        local now = chaos.now()
        if now < nextFlap then return end
        nextFlap = now + 0.35
        open = not open
        for door = 0, 5 do
            if open then VEHICLE.SET_VEHICLE_DOOR_OPEN(v, door, false, false)
            else VEHICLE.SET_VEHICLE_DOOR_SHUT(v, door, false) end
        end
    end,
    stop = function()
        shut(lastVeh)
        shut(chaos.vehicle())
        lastVeh = nil
    end,
}
