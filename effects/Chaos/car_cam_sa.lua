-- Low classic trailing chase camera behind your vehicle (toggles off safely when exiting).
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
    name = "San Andreas Car Camera",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "short",
    desc = "Low trailing arcade vehicle camera.",
    usable = function()
        return chaos.vehicle() ~= nil
            and not _G._chaosCustomCam
            and not chaos.inCutscene()
            and (CAM.IS_GAMEPLAY_CAM_RENDERING() or CAM.IS_CINEMATIC_CAM_RENDERING())
            and not STREAMING.IS_PLAYER_SWITCH_IN_PROGRESS()
            and not CAM.IS_SCREEN_FADED_OUT()
    end,
    start = function()
        teardown()
        local me, v = chaos.player(), chaos.vehicle()
        if chaos.inCutscene() or not v or not v:exists() or not canOverrideCam(me) then return end
        cam = CAM.CREATE_CAMERA(chaos.joaat("DEFAULT_SCRIPTED_CAMERA"), true)
        if cam == 0 then return end
        _G._chaosCustomCam = true
        CAM.ATTACH_CAM_TO_ENTITY(cam, v, chaos.vec(0.0, -5.6, 1.5), true)
        CAM.POINT_CAM_AT_ENTITY(cam, v, chaos.vec(0.0, 2.5, 0.5), true)
        CAM.SET_CAM_FOV(cam, 62.0)
        setCamRender(true)
    end,
    tick = function()
        if cam == 0 then return end
        local me, v = chaos.player(), chaos.vehicle()
        if not v or not v:exists() or not canOverrideCam(me) then teardown(); return end
        if chaos.inCutscene() then setCamRender(false); return end
        setCamRender(true)
    end,
    stop = teardown,
}
