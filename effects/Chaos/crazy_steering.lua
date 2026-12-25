-- Adds mild steering pull, gentle inversion, or reduced steering while keeping control responsive.
local mode, nextChange, lastVeh = 1, 0, nil

chaos.effect{
    name = "Crazy Steering",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "Steering gently pulls left/right, softens, or partially inverts.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() mode, nextChange, lastVeh = math.random(1, 4), chaos.now() + 2.5, nil end,
    tick = function()
        local v = chaos.vehicle()
        if lastVeh and lastVeh ~= v and lastVeh:exists() then VEHICLE.SET_VEHICLE_STEER_BIAS(lastVeh, 0.0) end
        lastVeh = v
        if not v or not v:exists() then return end
        local now = chaos.now()
        if now >= nextChange then
            nextChange = now + 2.5
            mode = math.random(1, 4)
        end
        local raw = PAD.GET_CONTROL_UNBOUND_NORMAL(0, "INPUT_VEH_MOVE_LR")
        if mode == 1 then
            VEHICLE.SET_VEHICLE_STEER_BIAS(v, 0.0)
            PAD.DISABLE_CONTROL_ACTION(0, "INPUT_VEH_MOVE_LR", true)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_MOVE_LR", -raw * 0.70)
        elseif mode == 2 then
            VEHICLE.SET_VEHICLE_STEER_BIAS(v, 0.28)
        elseif mode == 3 then
            VEHICLE.SET_VEHICLE_STEER_BIAS(v, -0.28)
        else
            VEHICLE.SET_VEHICLE_STEER_BIAS(v, 0.0)
            PAD.DISABLE_CONTROL_ACTION(0, "INPUT_VEH_MOVE_LR", true)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_MOVE_LR", raw * 0.45)
        end
    end,
    stop = function()
        if lastVeh and lastVeh:exists() then VEHICLE.SET_VEHICLE_STEER_BIAS(lastVeh, 0.0) end
        local v = chaos.vehicle()
        if v and v:exists() then VEHICLE.SET_VEHICLE_STEER_BIAS(v, 0.0) end
        lastVeh = nil
    end,
}
