-- Continuously orbits the camera smoothly around you or your vehicle.
local cam, camActive, t0 = 0, false, 0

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
    name = "Spin Cam",
    category = "World",
    metaCategory = "Difficult",
    type = "short",
    desc = "Continuously orbits the camera around you.",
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
        t0 = chaos.now()
        local v = chaos.vehicle()
        local ref = (v and v:exists()) and v or me
        local c = chaos.coords(ref)
        CAM.SET_CAM_COORD(cam, chaos.vec(c.x + 4.0, c.y, c.z + 1.8), false)
        CAM.POINT_CAM_AT_ENTITY(cam, ref, chaos.vec(0.0, 0.0, 0.5), true)
        CAM.SET_CAM_FOV(cam, CAM.GET_GAMEPLAY_CAM_FOV())
        setCamRender(true)
    end,
    tick = function()
        if cam == 0 then return end
        local me = chaos.player()
        if not canOverrideCam(me) then teardown(); return end
        if chaos.inCutscene() then setCamRender(false); return end
        local v = chaos.vehicle()
        local ref = (v and v:exists()) and v or me
        local c = chaos.coords(ref)
        local inVeh = (ref == v)
        local rad = inVeh and 5.8 or 3.6
        local h = inVeh and 2.4 or 1.6
        local ang = (chaos.now() - t0) * 2.2
        local target = chaos.vec(c.x + math.cos(ang) * rad, c.y + math.sin(ang) * rad, c.z + h)
        local origin = chaos.vec(c.x, c.y, c.z + 0.7)
        local hit, at = chaos.probe(origin, target, ref)
        if hit and at then
            local dx, dy, dz = at.x - origin.x, at.y - origin.y, at.z - origin.z
            local dist = math.sqrt(dx * dx + dy * dy + dz * dz)
            if dist > 0.6 then
                local s = (dist - 0.35) / dist
                target = chaos.vec(origin.x + dx * s, origin.y + dy * s, origin.z + dz * s)
            end
        end
        CAM.SET_CAM_COORD(cam, target, false)
        CAM.POINT_CAM_AT_ENTITY(cam, ref, chaos.vec(0.0, 0.0, 0.5), true)
        CAM.SET_CAM_FOV(cam, CAM.GET_GAMEPLAY_CAM_FOV())
        setCamRender(true)
    end,
    stop = teardown,
}
