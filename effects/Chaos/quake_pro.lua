-- Widens your field of view to Quake Pro (1.5x FOV) with immediate camera sync and temporary weapon-wheel release.
local cam, camRendering, wheelUntil = 0, false, 0

local weaponControls = {
    "INPUT_SELECT_WEAPON", "INPUT_OPEN_WHEEL_MENU",
    "INPUT_NEXT_WEAPON", "INPUT_PREV_WEAPON",
    "INPUT_SELECT_NEXT_WEAPON", "INPUT_SELECT_PREV_WEAPON",
    "INPUT_WEAPON_WHEEL_NEXT", "INPUT_WEAPON_WHEEL_PREV",
    "INPUT_VEH_SELECT_NEXT_WEAPON", "INPUT_VEH_SELECT_PREV_WEAPON",
}

local function canOverrideCam(me)
    if not me or not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) then return false end
    if STREAMING.IS_PLAYER_SWITCH_IN_PROGRESS() or CAM.IS_SCREEN_FADED_OUT() or CAM.IS_SCREEN_FADING_OUT() then return false end
    return true
end

local function setRendering(on)
    if cam == 0 or camRendering == on then return end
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
    camRendering = on
end

local function teardown()
    if cam ~= 0 then
        setRendering(false)
        CAM.DESTROY_CAM(cam, false)
        cam = 0
    end
    chaos.scriptCam(0)
    camRendering = false
    _G._chaosCustomCam = nil
end

local function switchingWeapon()
    for _, c in ipairs(weaponControls) do
        PAD.ENABLE_CONTROL_ACTION(0, c, true)
        if PAD.IS_CONTROL_PRESSED(0, c) or math.abs(PAD.GET_CONTROL_UNBOUND_NORMAL(0, c)) > 0.15 then
            return true
        end
    end
    return false
end

chaos.effect{
    name = "Quake Pro",
    category = "Player",
    metaCategory = "Harmless",
    type = "short",
    desc = "Wide 1.5x Quake Pro field of view.",
        usable = function()
        return not _G._chaosCustomCam
            and not chaos.inCutscene()
            and (CAM.IS_GAMEPLAY_CAM_RENDERING() or CAM.IS_CINEMATIC_CAM_RENDERING())
            and not STREAMING.IS_PLAYER_SWITCH_IN_PROGRESS()
            and not CAM.IS_SCREEN_FADED_OUT()
    end,
    start = function()
        teardown()
        wheelUntil = 0
        local me = chaos.player()
        if chaos.inCutscene() or not canOverrideCam(me) then return end
        cam = CAM.CREATE_CAMERA(chaos.joaat("DEFAULT_SCRIPTED_CAMERA"), true)
        if cam == 0 then return end
        _G._chaosCustomCam = true
        CAM.SET_CAM_COORD(cam, CAM.GET_GAMEPLAY_CAM_COORD(), true)
        CAM.SET_CAM_ROT(cam, CAM.GET_GAMEPLAY_CAM_ROT(2), 2, true)
        CAM.SET_CAM_FOV(cam, math.min(125.0, math.max(55.0, CAM.GET_GAMEPLAY_CAM_FOV() * 1.5)))
        setRendering(true)
    end,
    tick = function()
        if cam == 0 then return end
        local me = chaos.player()
        if not canOverrideCam(me) then teardown(); return end
        if chaos.inCutscene() then setRendering(false); return end
        local now = chaos.now()
        if switchingWeapon() then wheelUntil = now + 0.55 end
        if now < wheelUntil then
            setRendering(false)
            return
        end
        CAM.SET_CAM_COORD(cam, CAM.GET_GAMEPLAY_CAM_COORD(), true)
        CAM.SET_CAM_ROT(cam, CAM.GET_GAMEPLAY_CAM_ROT(2), 2, true)
        CAM.SET_CAM_FOV(cam, math.min(125.0, math.max(55.0, CAM.GET_GAMEPLAY_CAM_FOV() * 1.5)))
        setRendering(true)
    end,
    stop = teardown,
}
