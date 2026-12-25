-- Classic top-down GTA 2 overhead camera locked to world north (never rotates) with player dead-center.
local cam, downPitch, camActive = 0, -math.pi * 0.499, false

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
    name = "GTA 2",
    category = "World",
    metaCategory = "Harmless",
    type = "short",
    desc = "Fixed top-down overhead camera centered on you that never rotates.",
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
        -- Probe whether SET_CAM_ROT expects degrees (~-89.4) or radians (~-1.56) cleanly without ambiguity.
        CAM.SET_CAM_COORD(cam, chaos.vec(0.0, 0.0, 100.0), false)
        CAM.POINT_CAM_AT_COORD(cam, chaos.vec(0.0, 1.0, 0.0))
        local sample = CAM.GET_CAM_ROT(cam, 2)
        CAM.STOP_CAM_POINTING(cam)
        downPitch = (math.abs(sample.x) > 10.0) and -89.9 or (-math.pi * 0.499)

        local p = chaos.coords(me)
        CAM.SET_CAM_COORD(cam, chaos.vec(p.x, p.y, p.z + 28.0), false)
        CAM.SET_CAM_ROT(cam, chaos.vec(downPitch, 0.0, 0.0), 2, false)
        setCamRender(true)
    end,
    tick = function()
        if cam == 0 then return end
        local me = chaos.player()
        if not canOverrideCam(me) then teardown(); return end
        if chaos.inCutscene() then setCamRender(false); return end
        local m = chaos.mover()
        local spd = (m and m:exists()) and ENTITY.GET_ENTITY_SPEED(m) or 0.0
        local p = chaos.coords(me)
        CAM.SET_CAM_COORD(cam, chaos.vec(p.x, p.y, p.z + 24.0 + math.min(28.0, spd * 0.7)), false)
        CAM.SET_CAM_ROT(cam, chaos.vec(downPitch, 0.0, 0.0), 2, false)
        setCamRender(true)
    end,
    stop = teardown,
}
