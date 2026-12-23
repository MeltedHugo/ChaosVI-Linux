-- Disables vehicle brake/handbrake inputs and prevents forward braking from slowing your vehicle.
local controls = {"INPUT_VEH_BRAKE", "INPUT_VEH_HANDBRAKE"}
local lastVeh, prevSpeed = nil, 0

chaos.effect{
    name = "Brake Failure",
    category = "Vehicles",
    type = "short",
    desc = "Your vehicle's brakes stop working.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() lastVeh, prevSpeed = nil, 0 end,
    tick = function(dt)
        local v = chaos.vehicle()
        if not v or not v:exists() then
            lastVeh, prevSpeed = nil, 0
            return
        end
        local braking = PAD.GET_CONTROL_UNBOUND_NORMAL(0, "INPUT_VEH_BRAKE") > 0.05
            or PAD.GET_CONTROL_UNBOUND_NORMAL(0, "INPUT_VEH_HANDBRAKE") > 0.05
        for _, c in ipairs(controls) do
            PAD.DISABLE_CONTROL_ACTION(0, c, true)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, c, 0.0)
        end
        VEHICLE.SET_VEHICLE_HANDBRAKE(v, false)
        local speed = ENTITY.GET_ENTITY_SPEED(v)
        if v == lastVeh and braking and not ENTITY.IS_ENTITY_IN_AIR(v) and prevSpeed > 2.0
            and speed < prevSpeed and speed > prevSpeed * 0.6 then
            speed = math.max(speed, prevSpeed - math.min(dt or 0.016, 0.1) * 0.6)
            VEHICLE.SET_VEHICLE_FORWARD_SPEED(v, speed, false)
        end
        lastVeh = v
        prevSpeed = speed
    end,
    stop = function() lastVeh, prevSpeed = nil, 0 end,
}
