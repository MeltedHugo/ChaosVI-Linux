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
    tick = function()
        local v = chaos.vehicle()
        if not v or not v:exists() then
            lastVeh, prevSpeed = nil, 0
            return
        end
        for _, c in ipairs(controls) do PAD.DISABLE_CONTROL_ACTION(0, c, true) end
        VEHICLE.SET_VEHICLE_HANDBRAKE(v, false)
        local speed = ENTITY.GET_ENTITY_SPEED(v)
        local braking = PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_BRAKE") > 0.05
            or PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_MOVE_UD") > 0.15
        if v == lastVeh and braking and not ENTITY.IS_ENTITY_IN_AIR(v) and prevSpeed > 2.0 and speed < prevSpeed then
            VEHICLE.SET_VEHICLE_FORWARD_SPEED(v, prevSpeed, false)
            speed = prevSpeed
        end
        lastVeh = v
        prevSpeed = speed
    end,
    stop = function() lastVeh, prevSpeed = nil, 0 end,
}
