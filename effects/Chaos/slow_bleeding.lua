-- Carpets the floor everywhere you go with blood pools and decals while slowly draining health to 1 HP.
local lastPos, nextStill, nextZone, nextDmg, flashUntil = nil, 0, 0, 0, 0
local packs = {"BigHitByVehicle", "Fall", "Explosion_Med", "SCR_TracySplash"}

local function dropPoolAt(x, y, gz, sx, sy)
    local gp = chaos.vec(x, y, gz + 0.02)
    GRAPHICS._ADD_BLOOD_POOL(gp, true)
    GRAPHICS._ADD_BLOOD_POOL_2(gp, sx, sy, 1.0, true, 1.0, true)
end

local function carpetBlood(me, c)
    local gz = chaos.groundZ(c) or (c.z - 0.95)
    GRAPHICS._ADD_BLOOD_POOLS_FOR_PED(me)
    GRAPHICS._ADD_BLOOD_POOLS_FOR_PED_WITH_PARAMS(me, 3.6, 3.6, 1.0, 0)
    dropPoolAt(c.x, c.y, gz, 2.8, 2.2)
    dropPoolAt(c.x + (math.random() - 0.5) * 1.2, c.y + (math.random() - 0.5) * 1.2, gz, 2.3, 1.8)
    dropPoolAt(c.x + (math.random() - 0.5) * 1.8, c.y + (math.random() - 0.5) * 1.8, gz, 2.0, 1.6)
end

chaos.effect{
    name = "Slow Bleeding",
    category = "Player",
    metaCategory = "Probably Deadly",
    type = "long",
    desc = "You bleed heavily everywhere you go until dropping down to 1 HP.",
    start = function()
        local now = chaos.now()
        lastPos, nextStill, nextZone, nextDmg, flashUntil = nil, 0, 0, now + 0.9, 0
    end,
    tick = function()
        local now = chaos.now()
        if now < flashUntil then
            local a = math.floor(math.max(0.0, math.min(1.0, (flashUntil - now) / 0.28)) * 90.0)
            chaos.drawRect(0.0, 0.0, 1.0, 0.040, 0xB80A0A00 + a)
            chaos.drawRect(0.0, 0.960, 1.0, 0.040, 0xB80A0A00 + a)
            chaos.drawRect(0.0, 0.040, 0.022, 0.920, 0xB80A0A00 + a)
            chaos.drawRect(0.978, 0.040, 0.022, 0.920, 0xB80A0A00 + a)
        end
        local me = chaos.player()
        if chaos.inCutscene() or not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) then return end

        local c = chaos.coords(me)
        local moved = not lastPos
            or ((c.x - lastPos.x) * (c.x - lastPos.x) + (c.y - lastPos.y) * (c.y - lastPos.y) >= 0.05)
        if moved or now >= nextStill then
            lastPos = c
            nextStill = now + 0.09
            carpetBlood(me, c)
        end

        if now >= nextZone then
            nextZone = now + 0.30
            for z = 0, 5 do
                PED.APPLY_PED_BLOOD_DAMAGE_BY_ZONE(me, z * 1.0, 0.5, 0.5, 1.0)
            end
        end

        if now < nextDmg then return end
        nextDmg = now + 1.05
        flashUntil = now + 0.28
        PED.APPLY_PED_DAMAGE_PACK(me, chaos.joaat(packs[math.random(#packs)]), 0.45, 1.0)
        if chaos.godMode() then return end
        local hp = ENTITY.GET_ENTITY_HEALTH(me)
        if hp > 1 then
            local dmg = math.min(3, hp - 1)
            PED.APPLY_DAMAGE_TO_PED(me, dmg, 0, nil, false, 0)
            if me:exists() and ENTITY.GET_ENTITY_HEALTH(me) < 1 and not PED.IS_PED_DEAD_OR_DYING(me, true) then
                ENTITY.SET_ENTITY_HEALTH(me, 1, nil, false, false)
            end
        end
    end,
}
