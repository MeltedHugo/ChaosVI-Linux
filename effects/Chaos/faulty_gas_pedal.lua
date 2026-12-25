-- Weakens engine power (0.25x), caps speed (~30 mph), and sputters/cuts throttle intermittently.
local lastVeh = nil

local function resetVeh(v)
    if v and v:exists() then
        VEHICLE.SET_VEHICLE_CHEAT_POWER_INCREASE(v, 1.0)
        VEHICLE.SET_VEHICLE_MAX_SPEED(v, 0.0)
    end
end

chaos.effect{
    name = "Faulty Gas Pedal",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "long",
    desc = "Cuts engine power to 25%, caps top speed, and makes the throttle sputter.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() lastVeh = nil end,
    tick = function()
        local v = chaos.vehicle()
        if lastVeh and lastVeh ~= v then resetVeh(lastVeh) end
        lastVeh = v
        if not v or not v:exists() then return end
        VEHICLE.SET_VEHICLE_CHEAT_POWER_INCREASE(v, 0.25)
        VEHICLE.SET_VEHICLE_MAX_SPEED(v, 13.5)
        local thr = PAD.GET_CONTROL_UNBOUND_NORMAL(0, "INPUT_VEH_ACCELERATE")
        if thr > 0.05 then
            local phase = (chaos.now() * 3.0) % 1.0
            local out = phase < 0.28 and 0.0 or (thr * 0.38)
            PAD.DISABLE_CONTROL_ACTION(0, "INPUT_VEH_ACCELERATE", true)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_ACCELERATE", out)
        end
    end,
    stop = function()
        resetVeh(lastVeh)
        resetVeh(chaos.vehicle())
        lastVeh = nil
    end,
}
