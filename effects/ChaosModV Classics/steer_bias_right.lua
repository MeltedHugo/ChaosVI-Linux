-- Constantly pulls your vehicle's steering to the right.
local lastVeh = nil

chaos.effect{
    name = "Steer Bias (Right)",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "Your vehicle pulls hard to the right.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() lastVeh = nil end,
    tick = function()
        local v = chaos.vehicle()
        if lastVeh and lastVeh ~= v and lastVeh:exists() then VEHICLE.SET_VEHICLE_STEER_BIAS(lastVeh, 0.0) end
        lastVeh = v
        if v and v:exists() then VEHICLE.SET_VEHICLE_STEER_BIAS(v, -0.55) end
    end,
    stop = function()
        if lastVeh and lastVeh:exists() then VEHICLE.SET_VEHICLE_STEER_BIAS(lastVeh, 0.0) end
        local v = chaos.vehicle()
        if v and v:exists() then VEHICLE.SET_VEHICLE_STEER_BIAS(v, 0.0) end
        lastVeh = nil
    end,
}
