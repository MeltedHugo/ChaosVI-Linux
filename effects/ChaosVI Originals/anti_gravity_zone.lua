-- People and vehicles within 40 m (up to 32 each) lose gravity, rise up to 15 m, and hover there while preserving
-- horizontal momentum. Entities leaving the 52 m bubble (or distant ones when crowded) get gravity restored so newly
-- encountered vehicles and peds near you always lift immediately.
local lift, ceiling = 5.5, 15.0
local zoneRadius, leaveRadius, maxPerKind = 40.0, 52.0, 32
local floaters, lastTick, nextScan = {}, 0, 0

local function distSq(a, b)
    local dx, dy, dz = a.x - b.x, a.y - b.y, a.z - b.z
    return dx * dx + dy * dy + dz * dz
end

local function release(key, f)
    if f and f.e and f.e:exists() then
        ENTITY.SET_ENTITY_HAS_GRAVITY(f.e, true)
        PHYSICS.ACTIVATE_PHYSICS(f.e)
    end
    floaters[key] = nil
end

local function countKind(isPed)
    local n, farthestKey, farthestD2 = 0, nil, -1.0
    for k, f in pairs(floaters) do
        if f.ped == isPed then
            n = n + 1
            if f.d2 and f.d2 > farthestD2 then
                farthestKey, farthestD2 = k, f.d2
            end
        end
    end
    return n, farthestKey, farthestD2
end

local function add(e, isPed, now, d2)
    local key = tostring(e)
    if floaters[key] then return end
    local n, farKey, farD2 = countKind(isPed)
    if n >= maxPerKind then
        -- If the bucket is full, swap out a much farther entity so vehicles right next to the player still trigger.
        if farKey and farD2 > d2 + 25.0 then
            release(farKey, floaters[farKey])
        else
            return
        end
    end
    if not isPed then
        PHYSICS.ACTIVATE_PHYSICS(e)
        VEHICLE.SET_VEHICLE_HANDBRAKE(e, false)
    else
        PED.SET_PED_CAN_RAGDOLL(e, true)
    end
    ENTITY.SET_ENTITY_HAS_GRAVITY(e, false)
    chaos.push(e, 0, 0, isPed and lift or 3.5)
    floaters[key] = {e = e, baseZ = chaos.coords(e).z, kicked = now, ped = isPed, d2 = d2}
end

chaos.effect{
    name = "Anti-Gravity Zone",
    category = "World",
    metaCategory = "Difficult",
    type = "short",
    desc = "People and vehicles around you float up and hang in the air.",
    start = function() floaters, lastTick, nextScan = {}, chaos.now(), 0 end,
    tick = function()
        local now = chaos.now()
        local dt = math.max(0.005, math.min(now - (lastTick > 0 and lastTick or now), 0.05))
        lastTick = now
        local me = chaos.player()
        if not me or not me:exists() then return end

        if now >= nextScan then
            nextScan = now + 0.2
            local mePos = chaos.coords(me)
            local leaveSq = leaveRadius * leaveRadius
            for key, f in pairs(floaters) do
                if not f.e:exists() then
                    floaters[key] = nil
                else
                    local d2 = distSq(chaos.coords(f.e), mePos)
                    if d2 > leaveSq then
                        release(key, f)
                    else
                        f.d2 = d2
                    end
                end
            end

            local mine = chaos.vehicle()
            for _, v in ipairs(chaos.vehiclesWide(zoneRadius, maxPerKind)) do
                if v ~= mine and v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
                    add(v, false, now, distSq(chaos.coords(v), mePos))
                end
            end
            for _, p in ipairs(chaos.pedsWide(zoneRadius, maxPerKind)) do
                if p ~= me and p:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p) then
                    add(p, true, now, distSq(chaos.coords(p), mePos))
                end
            end
        end

        for _, f in pairs(floaters) do
            if f.e:exists() then
                local z = chaos.coords(f.e).z
                local atTop = z >= f.baseZ + ceiling
                local vel = ENTITY.VI_GET_ENTITY_BONE_POSITION_PACKED(f.e, -1)
                if not f.ped then
                    local vz = atTop and 0.0 or math.min(lift, math.max(vel.z, 0.5) + 10.0 * dt)
                    ENTITY.SET_ENTITY_VELOCITY(f.e, chaos.vec(vel.x, vel.y, vz))
                elseif z < f.baseZ + 0.5 and not PED.IS_PED_RAGDOLL(f.e) and now - f.kicked > 0.6 then
                    chaos.push(f.e, 0, 0, lift)
                    f.kicked = now
                else
                    ENTITY.SET_ENTITY_VELOCITY(f.e, chaos.vec(vel.x * 0.98, vel.y * 0.98, atTop and 0.0 or lift))
                end
            end
        end
    end,
    stop = function()
        for key, f in pairs(floaters) do release(key, f) end
        floaters = {}
    end,
}
