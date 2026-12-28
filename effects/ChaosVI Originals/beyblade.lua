-- Every vehicle within 400 m (up to 150, parked and occupied), not yours: wakes parked physics, releases handbrakes,
-- removes chassis friction, and spins smoothly around Z while preserving and sustaining world velocity so moving
-- vehicles keep traveling and colliding instead of jerking or freezing in place.
-- Note: 0x27306B56B7FA2D4E is ENTITY::GET_ENTITY_VELOCITY(e, -1) (exposed as VI_GET_ENTITY_BONE_POSITION_PACKED).
local spinning, touched, nextScan, lastTick, logged = {}, {}, 0, 0, false

local function dist(a, b)
    return math.sqrt((a.x - b.x)^2 + (a.y - b.y)^2 + (a.z - b.z)^2)
end

local function isPlayerVehicle(me, mine, v)
    if v == mine or PED.IS_PED_IN_VEHICLE(me, v, false, false, false) then return true end
    if not VEHICLE.IS_VEHICLE_SEAT_FREE(v, -1) then
        local drv = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, -1)
        if drv and drv:exists() and PED.IS_PED_A_PLAYER(drv) then return true end
    end
    return false
end

local function restoreVehicle(v)
    if v and v:exists() then
        ENTITY.SET_ENTITY_INVINCIBLE(v, false)
        VEHICLE.SET_VEHICLE_FRICTION_OVERRIDE(v, -1.0)
    end
end

local function clearAll()
    for _, v in pairs(touched) do restoreVehicle(v) end
    spinning, touched = {}, {}
end

chaos.effect{
    name = "Beyblade",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "Every vehicle within 400 m spins like a top, boats too: parked ones and NPCs', not yours.",
    start = function() spinning, touched, nextScan, lastTick, logged = {}, {}, 0, chaos.now(), false end,
    tick = function()
        local now = chaos.now()
        local stepDt = math.max(0.005, math.min(now - (lastTick > 0 and lastTick or now), 0.05))
        lastTick = now
        local me, mine = chaos.player(), chaos.vehicle()
        if not me or not me:exists() then return end

        if now >= nextScan then
            nextScan = now + 0.45
            spinning = chaos.vehiclesWide(400, 150)
            if not logged then
                logged = true
                local d1 = -1.0
                if spinning[1] and spinning[1]:exists() then
                    d1 = dist(chaos.coords(spinning[1]), chaos.coords(me))
                end
                chaos.log(string.format("Beyblade: spinning %d vehicles (closest %.1f m)", #spinning, d1))
            end
        end

        local stepRad = stepDt * 10.0
        local stepDeg = stepDt * 573.0
        local spin = chaos.vec(0.0, 0.0, 10.0)
        local velBoost = math.min(1.0 + 3.0 * stepDt, 1.2)

        for _, v in ipairs(spinning) do
            if v:exists() then
                local k = tostring(v)
                if isPlayerVehicle(me, mine, v) then
                    if touched[k] then
                        restoreVehicle(v)
                        touched[k] = nil
                    end
                else
                    -- Read true world velocity BEFORE SET_ENTITY_ROTATION (which resets linear velocity).
                    local vel = ENTITY.VI_GET_ENTITY_BONE_POSITION_PACKED(v, -1)
                    local horiz = math.sqrt(vel.x * vel.x + vel.y * vel.y)

                    if not touched[k] then
                        touched[k] = v
                        PHYSICS.ACTIVATE_PHYSICS(v)
                        VEHICLE.SET_VEHICLE_HANDBRAKE(v, false)
                        -- Nudge occupied NPC cars waiting in traffic so they keep swirling through streets.
                        if horiz < 3.0 and not VEHICLE.IS_VEHICLE_SEAT_FREE(v, -1) then
                            local fwd = ENTITY.GET_ENTITY_FORWARD_VECTOR(v)
                            vel = chaos.vec(fwd.x * 9.0, fwd.y * 9.0, vel.z)
                            horiz = 9.0
                        end
                    elseif horiz > 0.35 and horiz < 10.0 then
                        -- Sustain momentum against sideways tire scrub while spinning.
                        vel = chaos.vec(vel.x * velBoost, vel.y * velBoost, vel.z)
                    end

                    ENTITY.SET_ENTITY_INVINCIBLE(v, true)
                    VEHICLE.SET_VEHICLE_FRICTION_OVERRIDE(v, 0.0)

                    local r = ENTITY.GET_ENTITY_ROTATION(v, 2)
                    local isDeg = math.abs(r.x) > 6.4 or math.abs(r.y) > 6.4 or math.abs(r.z) > 6.4
                    local nz
                    if isDeg then
                        nz = (r.z + stepDeg) % 360.0
                    else
                        nz = r.z + stepRad
                        if nz > math.pi then nz = nz - 2.0 * math.pi end
                    end
                    ENTITY.SET_ENTITY_ROTATION(v, chaos.vec(r.x, r.y, nz), 2, true)
                    ENTITY.SET_ENTITY_ANGULAR_VELOCITY(v, spin)
                    if horiz > 0.05 or math.abs(vel.z) > 0.05 then
                        ENTITY.SET_ENTITY_VELOCITY(v, vel)
                    end
                end
            end
        end
    end,
    stop = clearAll,
}
