-- AI takes control of your vehicle and drives around automatically until the effect ends.
local drivingVeh, nextReapply = nil, 0
local blockControls = {"INPUT_VEH_ACCELERATE", "INPUT_VEH_BRAKE", "INPUT_VEH_MOVE_LR", "INPUT_VEH_HANDBRAKE"}

chaos.effect{
    name = "Autopilot",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "AI takes the wheel and drives wherever it wants.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() drivingVeh, nextReapply = nil, 0 end,
    tick = function()
        local me, v = chaos.player(), chaos.vehicle()
        if chaos.inCutscene() or not me:exists() or not v or not v:exists() then
            if drivingVeh then
                if me:exists() and not chaos.inCutscene() then TASK.CLEAR_PED_TASKS(me, false, false) end
                drivingVeh = nil
            end
            return
        end
        for _, c in ipairs(blockControls) do PAD.DISABLE_CONTROL_ACTION(0, c, true) end
        local now = chaos.now()
        if v ~= drivingVeh or now >= nextReapply then
            drivingVeh, nextReapply = v, now + 4.0
            TASK.TASK_VEHICLE_DRIVE_WANDER(me, v, 28.0, 786603, true)
        end
    end,
    stop = function()
        local me = chaos.player()
        if drivingVeh and me:exists() then TASK.CLEAR_PED_TASKS(me, false, false) end
        drivingVeh = nil
    end,
}
