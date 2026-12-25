-- Every vehicle within 400 m (up to 150, parked and occupied), boats too, not yours: wakes parked physics, releases
-- handbrakes, and spins every vehicle smoothly around Z every frame.
local spinning, woken, nextScan, lastTick, logged = {}, {}, 0, 0, false

local function dist(a, b)
    return math.sqrt((a.x - b.x)^2 + (a.y - b.y)^2 + (a.z - b.z)^2)
end

chaos.effect{
    name = "Beyblade",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "Every vehicle within 400 m spins like a top, boats too: parked ones and NPCs', not yours.",
    start = function() spinning, woken, nextScan, lastTick, logged = {}, {}, 0, chaos.now(), false end,
    tick = function()
        local now = chaos.now()
        local stepDt = math.max(0.005, math.min(now - (lastTick > 0 and lastTick or now), 0.05))
        lastTick = now
        local me, mine = chaos.player(), chaos.vehicle()
        if now >= nextScan then
            nextScan = now + 0.45
            spinning = chaos.vehiclesWide(400, 150)
            local alive = {}
            for _, v in ipairs(spinning) do
                if v ~= mine and v:exists() and not PED.IS_PED_IN_VEHICLE(me, v, false, false, false) then
                    local k = tostring(v)
                    alive[k] = true
                    if not woken[k] then
                        PHYSICS.ACTIVATE_PHYSICS(v)
                        VEHICLE.SET_VEHICLE_HANDBRAKE(v, false)
                    end
                end
            end
            woken = alive
            if not logged then
                logged = true
                local d1 = -1.0
                if spinning[1] and spinning[1]:exists() and me:exists() then
                    d1 = dist(chaos.coords(spinning[1]), chaos.coords(me))
                end
                chaos.log(string.format("Beyblade: spinning %d vehicles (closest %.1f m)", #spinning, d1))
            end
        end

        local stepRad = stepDt * 9.0
        local stepDeg = stepDt * 515.0
        local spin = chaos.vec(0, 0, 12)
        for _, v in ipairs(spinning) do
            if v ~= mine and v:exists() and not PED.IS_PED_IN_VEHICLE(me, v, false, false, false) then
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
            end
        end
    end,
    stop = function() spinning, woken = {}, {} end,
}
