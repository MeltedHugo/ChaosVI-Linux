-- Locks your view looking strictly behind you both on foot and inside vehicles.
local cam, camVeh = 0, nil

local lookControls = {
    "INPUT_AIM", "INPUT_ACCURATE_AIM", "INPUT_VEH_AIM", "INPUT_VEH_PASSENGER_AIM",
    "INPUT_LOOK_LR", "INPUT_LOOK_UD", "INPUT_LOOK_LEFT_ONLY", "INPUT_LOOK_RIGHT_ONLY",
    "INPUT_LOOK_UP_ONLY", "INPUT_LOOK_DOWN_ONLY",
    "INPUT_VEH_CIN_CAM", "INPUT_NEXT_CAMERA", "INPUT_VEH_CINEMATIC_LR", "INPUT_VEH_CINEMATIC_UD",
}

local function teardownCam()
    if cam ~= 0 then
        if CAM.IS_CAM_RENDERING(cam) then
            CAM.RENDER_SCRIPT_CAMS(false, false, 0, true, false, 0)
        end
        CAM.SET_CAM_ACTIVE(cam, false)
        CAM.DESTROY_CAM(cam, false)
        cam = 0
    end
    chaos.scriptCam(0)
    if camVeh ~= nil then _G._chaosCustomCam = nil end
    camVeh = nil
end

chaos.effect{
    name = "Forced Look Behind",
    category = "Player",
    metaCategory = "Difficult",
    type = "short",
    desc = "You can't stop looking behind you.",
    start = function() teardownCam() end,
    tick = function()
        if chaos.inCutscene() then
            teardownCam()
            return
        end
        for _, c in ipairs(lookControls) do
            PAD.DISABLE_CONTROL_ACTION(0, c, true)
            PAD.DISABLE_CONTROL_ACTION(2, c, true)
        end
        local me = chaos.player()
        if not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true)
            or STREAMING.IS_PLAYER_SWITCH_IN_PROGRESS() or CAM.IS_SCREEN_FADED_OUT() then
            teardownCam()
            return
        end
        local v = chaos.vehicle()
        if v and v:exists() then
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_LOOK_BEHIND", 1.0)
            if cam == 0 and not _G._chaosCustomCam then
                cam = CAM.CREATE_CAMERA(chaos.joaat("DEFAULT_SCRIPTED_CAMERA"), true)
                if cam ~= 0 then
                    _G._chaosCustomCam = true
                    camVeh = v
                    CAM.ATTACH_CAM_TO_ENTITY(cam, v, chaos.vec(0.0, 0.2, 1.85), true)
                    CAM.POINT_CAM_AT_ENTITY(cam, v, chaos.vec(0.0, -14.0, 0.9), true)
                    CAM.SET_CAM_ACTIVE(cam, true)
                    CAM.RENDER_SCRIPT_CAMS(true, false, 0, true, false, 0)
                    chaos.scriptCam(cam)
                end
            elseif cam ~= 0 and camVeh ~= v then
                camVeh = v
                CAM.ATTACH_CAM_TO_ENTITY(cam, v, chaos.vec(0.0, 0.2, 1.85), true)
                CAM.POINT_CAM_AT_ENTITY(cam, v, chaos.vec(0.0, -14.0, 0.9), true)
            end
        else
            teardownCam()
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_LOOK_BEHIND", 1.0)
        end
    end,
    stop = teardownCam,
}
