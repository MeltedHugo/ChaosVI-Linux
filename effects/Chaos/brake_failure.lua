-- Disables vehicle brakes and physically counteracts rapid braking deceleration while rolling.
local controls = {"INPUT_VEH_BRAKE", "INPUT_VEH_HANDBRAKE"}
local lastVeh, prevSpeed, overrides = nil, 0, 0

chaos.effect{
    name = "Brake Failure",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "Your vehicle's brakes stop working.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() lastVeh, prevSpeed, overrides = nil, 0, 0 end,
    tick = function(dt)
        local v = chaos.vehicle()
        if not v or not v:exists() then
            lastVeh, prevSpeed = nil, 0
            return
        end
        local step = math.max(0.005, math.min(dt or 0.016, 0.1))
        local rawBrake = PAD.GET_CONTROL_UNBOUND_NORMAL(0, "INPUT_VEH_BRAKE")
        local rawHand = PAD.GET_CONTROL_UNBOUND_NORMAL(0, "INPUT_VEH_HANDBRAKE")
        local pressed = PAD.IS_CONTROL_PRESSED(0, "INPUT_VEH_BRAKE") or PAD.IS_CONTROL_PRESSED(0, "INPUT_VEH_HANDBRAKE")
        for _, c in ipairs(controls) do
            PAD.DISABLE_CONTROL_ACTION(0, c, true)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, c, 0.0)
        end
        VEHICLE.SET_VEHICLE_HANDBRAKE(v, false)
        VEHICLE.STOP_BRINGING_VEHICLE_TO_HALT(v)

        local speed = ENTITY.GET_ENTITY_SPEED(v)
        local braking = pressed or rawBrake > 0.05 or rawHand > 0.05 or speed < (prevSpeed - step * 1.4)
        if v == lastVeh and not ENTITY.IS_ENTITY_IN_AIR(v) and prevSpeed > 2.5 and braking
            and speed < prevSpeed and speed > prevSpeed * 0.5 then
            speed = math.max(speed, prevSpeed - step * 0.7)
            VEHICLE.SET_VEHICLE_FORWARD_SPEED(v, speed, false)
            overrides = overrides + 1
        end
        lastVeh = v
        prevSpeed = speed
    end,
    stop = function()
        chaos.log("Brake Failure over: speed overrides=" .. overrides)
        lastVeh, prevSpeed, overrides = nil, 0, 0
    end,
}
