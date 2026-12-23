-- Holds the handbrake input and vehicle handbrake flag on your current vehicle; clears cleanly on exit or stop.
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
        if v and v:exists() then
            VEHICLE.SET_VEHICLE_HANDBRAKE(v, true)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_HANDBRAKE", 1.0)
        end
    end,
    stop = function()
        release(lastVeh)
        release(chaos.vehicle())
        lastVeh = nil
    end,
}
