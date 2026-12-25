-- Multiplies your vehicle's engine torque via SET_VEHICLE_CHEAT_POWER_INCREASE; restores 1.0 on exit or stop.
local lastVeh = nil

local function resetPower(v)
    if v and v:exists() then VEHICLE.SET_VEHICLE_CHEAT_POWER_INCREASE(v, 1.0) end
end

chaos.effect{
    name = "2.5x Vehicle Power",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "short",
    desc = "Your vehicle gets 2.5x engine power.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() lastVeh = nil end,
    tick = function()
        local v = chaos.vehicle()
        if lastVeh and lastVeh ~= v then resetPower(lastVeh) end
        lastVeh = v
        if v and v:exists() then VEHICLE.SET_VEHICLE_CHEAT_POWER_INCREASE(v, 2.5) end
    end,
    stop = function()
        resetPower(lastVeh)
        resetPower(chaos.vehicle())
        lastVeh = nil
    end,
}
