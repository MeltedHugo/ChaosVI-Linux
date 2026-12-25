-- Freezes the camera in place for 5 seconds while watching you walk or drive away from it.
local cam, camActive = 0, false

local function canOverrideCam(me)
    if not me or not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) then return false end
    if STREAMING.IS_PLAYER_SWITCH_IN_PROGRESS() or CAM.IS_SCREEN_FADED_OUT() or CAM.IS_SCREEN_FADING_OUT() then return false end
    return true
end

local function setCamRender(on)
    if cam == 0 or camActive == on then return end
    if on then
        CAM.SET_CAM_ACTIVE(cam, true)
        CAM.RENDER_SCRIPT_CAMS(true, false, 0, true, false, 0)
        chaos.scriptCam(cam)
    else
        if CAM.IS_CAM_RENDERING(cam) then
            CAM.RENDER_SCRIPT_CAMS(false, false, 0, true, false, 0)
        end
        CAM.SET_CAM_ACTIVE(cam, false)
        chaos.scriptCam(0)
    end
    camActive = on
end

local function teardown()
    if cam ~= 0 then
        setCamRender(false)
        CAM.DESTROY_CAM(cam, false)
        cam = 0
    end
    chaos.scriptCam(0)
    camActive = false
    _G._chaosCustomCam = nil
end

chaos.effect{
    name = "Goodbye",
    category = "World",
    metaCategory = "Difficult",
    type = "short",
    duration = 5,
    desc = "Leaves the camera behind for 5 seconds while you walk or drive away.",
    usable = function()
        return not _G._chaosCustomCam
            and not chaos.inCutscene()
            and (CAM.IS_GAMEPLAY_CAM_RENDERING() or CAM.IS_CINEMATIC_CAM_RENDERING())
            and not STREAMING.IS_PLAYER_SWITCH_IN_PROGRESS()
            and not CAM.IS_SCREEN_FADED_OUT()
    end,
    start = function()
        teardown()
        local me = chaos.player()
        if chaos.inCutscene() or not canOverrideCam(me) then return end
        cam = CAM.CREATE_CAMERA(chaos.joaat("DEFAULT_SCRIPTED_CAMERA"), true)
        if cam == 0 then return end
        _G._chaosCustomCam = true
        CAM.SET_CAM_COORD(cam, CAM.GET_GAMEPLAY_CAM_COORD(), false)
        CAM.POINT_CAM_AT_ENTITY(cam, me, chaos.vec(0.0, 0.0, 0.5), true)
        setCamRender(true)
    end,
    tick = function()
        if cam == 0 then return end
        local me = chaos.player()
        if not canOverrideCam(me) then teardown(); return end
        if chaos.inCutscene() then setCamRender(false); return end
        CAM.POINT_CAM_AT_ENTITY(cam, me, chaos.vec(0.0, 0.0, 0.5), true)
        setCamRender(true)
    end,
    stop = teardown,
}
