-- Aiming picks up nearby peds or vehicles; shooting flings them away without snapping them back.
local held, heldIsPed, cooldownUntil, needReaim, lastThrown, ignoreUntil = nil, false, 0, false, nil, 0

local function aimDir()
    local r = CAM.GET_FINAL_RENDERED_CAM_ROT(2)
    local deg = math.abs(r.x) > 6.4 or math.abs(r.y) > 6.4 or math.abs(r.z) > 6.4
    local k = deg and (math.pi / 180.0) or 1.0
    local px, pz = r.x * k, r.z * k
    local cp = math.cos(px)
    return -math.sin(pz) * cp, math.cos(pz) * cp, math.sin(px)
end

local function pickAimedEntity(cam, dx, dy, dz, me, mine, now)
    local best, bestPed, bestScore = nil, false, 1e9
    local function consider(list, isPed)
        for _, e in ipairs(list) do
            if e ~= me and e ~= mine and e:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(e)
                and not (lastThrown == e and now < ignoreUntil) then
                local p = chaos.coords(e)
                local vx, vy, vz = p.x - cam.x, p.y - cam.y, p.z - cam.z
                local along = vx * dx + vy * dy + vz * dz
                if along > 2.5 and along < 40.0 then
                    local px, py, pz = vx - dx * along, vy - dy * along, vz - dz * along
                    local perp = math.sqrt(px * px + py * py + pz * pz)
                    if perp < 3.2 and perp < bestScore then
                        best, bestPed, bestScore = e, isPed, perp
                    end
                end
            end
        end
    end
    consider(chaos.nearbyVehicles(42, 24), false)
    consider(chaos.nearbyPeds(42, 24), true)
    return best, bestPed
end

chaos.effect{
    name = "Gravity Guns",
    category = "Player",
    metaCategory = "Harmless",
    type = "short",
    desc = "Aim to grab vehicles or people, shoot to launch them away.",
    start = function() held, heldIsPed, cooldownUntil, needReaim, lastThrown, ignoreUntil = nil, false, 0, false, nil, 0 end,
    tick = function()
        local me = chaos.player()
        if not me:exists() or chaos.vehicle() then held, needReaim = nil, false; return end
        local now = chaos.now()
        local aiming = PAD.IS_CONTROL_PRESSED(0, "INPUT_AIM")
        if not aiming then
            held = nil
            needReaim = false
            return
        end
        if needReaim then return end
        if held and not held:exists() then held = nil end
        local cam = CAM.GET_FINAL_RENDERED_CAM_COORD()
        local dx, dy, dz = aimDir()
        if not held and now >= cooldownUntil then
            held, heldIsPed = pickAimedEntity(cam, dx, dy, dz, me, nil, now)
        end
        if not held then return end
        if PED.IS_PED_SHOOTING(me) or PAD.IS_CONTROL_JUST_PRESSED(0, "INPUT_ATTACK") then
            if heldIsPed then chaos.throw(held, chaos.vec(dx * 38.0, dy * 38.0, dz * 38.0 + 7.0))
            else ENTITY.SET_ENTITY_VELOCITY(held, chaos.vec(dx * 50.0, dy * 50.0, dz * 50.0 + 6.0)) end
            lastThrown, ignoreUntil = held, now + 2.5
            held, cooldownUntil, needReaim = nil, now + 1.0, true
            return
        end
        local holdAt = chaos.vec(cam.x + dx * 6.5, cam.y + dy * 6.5, cam.z + dz * 6.5)
        local cur = chaos.coords(held)
        ENTITY.SET_ENTITY_VELOCITY(held, chaos.vec((holdAt.x - cur.x) * 7.0, (holdAt.y - cur.y) * 7.0, (holdAt.z - cur.z) * 7.0))
    end,
    stop = function() held, needReaim, lastThrown = nil, false, nil end,
}
