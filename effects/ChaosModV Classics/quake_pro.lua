-- Widens your field of view to Quake Pro (1.5x FOV) using a synced script camera with cutscene cleanup.
local cam = 0

local function canOverrideCam(me)
    if not me or not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) then return false end
    if STREAMING.IS_PLAYER_SWITCH_IN_PROGRESS() or CAM.IS_SCREEN_FADED_OUT() or CAM.IS_SCREEN_FADING_OUT() then return false end
    return true
end

local function teardown()
    if cam ~= 0 then
        CAM.RENDER_SCRIPT_CAMS(false, false, 0, true, false, 0)
        CAM.SET_CAM_ACTIVE(cam, false)
        CAM.DESTROY_CAM(cam, false)
        cam = 0
    end
    _G._chaosCustomCam = nil
end

chaos.effect{
    name = "Quake Pro",
    category = "Player",
    type = "short",
    desc = "Wide 1.5x Quake Pro field of view.",
    usable = function()
        return not _G._chaosCustomCam
            and (CAM.IS_GAMEPLAY_CAM_RENDERING() or CAM.IS_CINEMATIC_CAM_RENDERING())
            and not STREAMING.IS_PLAYER_SWITCH_IN_PROGRESS()
            and not CAM.IS_SCREEN_FADED_OUT()
    end,
    start = function()
        teardown()
        local me = chaos.player()
        if not canOverrideCam(me) then return end
        cam = CAM.CREATE_CAMERA(chaos.joaat("DEFAULT_SCRIPTED_CAMERA"), true)
        if cam == 0 then return end
        _G._chaosCustomCam = true
        CAM.SET_CAM_COORD(cam, CAM.GET_GAMEPLAY_CAM_COORD(), false)
        CAM.SET_CAM_ROT(cam, CAM.GET_GAMEPLAY_CAM_ROT(2), 2, false)
        CAM.SET_CAM_FOV(cam, math.min(125.0, math.max(55.0, CAM.GET_GAMEPLAY_CAM_FOV() * 1.5)))
        CAM.SET_CAM_ACTIVE(cam, true)
        CAM.RENDER_SCRIPT_CAMS(true, false, 0, true, false, 0)
    end,
    tick = function()
        if cam == 0 then return end
        if not canOverrideCam(chaos.player()) then teardown(); return end
        CAM.SET_CAM_COORD(cam, CAM.GET_GAMEPLAY_CAM_COORD(), false)
        CAM.SET_CAM_ROT(cam, CAM.GET_GAMEPLAY_CAM_ROT(2), 2, false)
        CAM.SET_CAM_FOV(cam, math.min(125.0, math.max(55.0, CAM.GET_GAMEPLAY_CAM_FOV() * 1.5)))
    end,
    stop = teardown,
}
