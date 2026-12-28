-- Simulates severe packet-loss rubber-banding for you, your vehicle, and nearby peds/vehicles.
local snaps, mode, nextAt, snapsLeft = {}, "capture", 0.0, 0

local function captureAll()
    snaps = {}
    local me = chaos.player()
    if not me or not me:exists() or ENTITY.IS_ENTITY_DEAD(me) then return end

    local seen = {}
    local myVeh = nil
    if PED.IS_PED_IN_ANY_VEHICLE(me, false, false, false) then
        myVeh = PED.GET_VEHICLE_PED_IS_USING(me, false)
        if not myVeh or not myVeh:exists() then myVeh = chaos.vehicle() end
    end

    if myVeh and myVeh:exists() and not ENTITY.IS_ENTITY_DEAD(myVeh) then
        seen[tostring(myVeh)] = true
        snaps[#snaps + 1] = {
            e = myVeh,
            isVeh = true,
            wasPlayer = true,
            pos = chaos.coords(myVeh),
            rot = ENTITY.GET_ENTITY_ROTATION(myVeh, 2),
            vel = ENTITY.VI_GET_ENTITY_BONE_POSITION_PACKED(myVeh, -1),
        }
    else
        snaps[#snaps + 1] = {
            e = me,
            isVeh = false,
            wasPlayer = true,
            pos = chaos.coords(me),
            heading = ENTITY.GET_ENTITY_HEADING(me),
            vel = ENTITY.VI_GET_ENTITY_BONE_POSITION_PACKED(me, -1),
        }
    end
    seen[tostring(me)] = true

    for _, v in ipairs(chaos.vehiclesWide(100, 32)) do
        local k = tostring(v)
        if not seen[k] and v:exists() and not ENTITY.IS_ENTITY_DEAD(v) and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
            seen[k] = true
            snaps[#snaps + 1] = {
                e = v,
                isVeh = true,
                pos = chaos.coords(v),
                rot = ENTITY.GET_ENTITY_ROTATION(v, 2),
                vel = ENTITY.VI_GET_ENTITY_BONE_POSITION_PACKED(v, -1),
            }
        end
    end

    for _, p in ipairs(chaos.pedsWide(80, 32)) do
        local k = tostring(p)
        if not seen[k] and p:exists() and not ENTITY.IS_ENTITY_DEAD(p)
            and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
            and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then
            seen[k] = true
            snaps[#snaps + 1] = {
                e = p,
                isVeh = false,
                pos = chaos.coords(p),
                heading = ENTITY.GET_ENTITY_HEADING(p),
                vel = ENTITY.VI_GET_ENTITY_BONE_POSITION_PACKED(p, -1),
            }
        end
    end
end

local function restoreAll()
    local me = chaos.player()
    local curVeh = (me and me:exists() and PED.IS_PED_IN_ANY_VEHICLE(me, false, false, false)) and chaos.vehicle() or nil
    for _, s in ipairs(snaps) do
        local e = s.e
        if e and e:exists() and not ENTITY.IS_ENTITY_DEAD(e) then
            if s.isVeh then
                if not s.wasPlayer or curVeh == e then
                    ENTITY.SET_ENTITY_COORDS_NO_OFFSET(e, s.pos, false, false, false, -1.0)
                    ENTITY.SET_ENTITY_ROTATION(e, s.rot, 2, true)
                    ENTITY.SET_ENTITY_VELOCITY(e, s.vel)
                end
            else
                if not PED.IS_PED_IN_ANY_VEHICLE(e, false, false, false) then
                    ENTITY.SET_ENTITY_COORDS_NO_OFFSET(e, s.pos, false, false, false, -1.0)
                    ENTITY.SET_ENTITY_HEADING(e, s.heading)
                    ENTITY.SET_ENTITY_VELOCITY(e, s.vel)
                end
            end
        end
    end
end

chaos.effect{
    name = "Lag",
    category = "World",
    metaCategory = "Annoying",
    type = "short",
    desc = "Simulates awful 1500 ms ping: you and everything around you keep rubber-banding back.",
    start = function()
        snaps = {}
        mode = "capture"
        nextAt = chaos.now() + 0.45
        snapsLeft = 0
    end,
    tick = function()
        if chaos.inCutscene() or chaos.teleporting() then return end
        local now = chaos.now()
        if now < nextAt then return end
        if mode == "capture" then
            captureAll()
            if #snaps > 0 then
                mode = "snap"
                snapsLeft = math.random() < 0.45 and 2 or 1
                nextAt = now + 0.35 + math.random() * 0.15
            else
                nextAt = now + 0.50
            end
        else
            restoreAll()
            snapsLeft = snapsLeft - 1
            if snapsLeft > 0 then
                nextAt = now + 0.32 + math.random() * 0.13
            else
                snaps = {}
                mode = "capture"
                nextAt = now + 0.55 + math.random() * 0.30
            end
        end
    end,
    stop = function()
        snaps = {}
        mode = "capture"
        snapsLeft = 0
    end,
}
