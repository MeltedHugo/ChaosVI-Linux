-- Holds the handbrake on your current vehicle; clears it when leaving the vehicle or on stop.
local lastVeh = nil

local function release(v)
    if v and v:exists() then VEHICLE.SET_VEHICLE_HANDBRAKE(v, false) end
end

chaos.effect{
    name = "Stuck Handbrake",
    category = "Vehicles",
    type = "short",
    desc = "Your vehicle's handbrake is stuck on.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() lastVeh = nil end,
    tick = function()
        local v = chaos.vehicle()
        if lastVeh and lastVeh ~= v then release(lastVeh) end
        lastVeh = v
        if v and v:exists() then VEHICLE.SET_VEHICLE_HANDBRAKE(v, true) end
    end,
    stop = function()
        release(lastVeh)
        release(chaos.vehicle())
        lastVeh = nil
    end,
}
