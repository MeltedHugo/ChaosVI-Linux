-- Leaves a heavy trail of blood pools and ped blood splatters while slowly draining health down to 1 HP.
local nextSplatter, nextDmg, flashUntil = 0, 0, 0
local packs = {"BigHitByVehicle", "Fall", "Explosion_Med", "SCR_TracySplash"}

local function dropPool(pos, sx, sy)
    local p = chaos.vec(pos.x + (math.random() - 0.5) * 1.4, pos.y + (math.random() - 0.5) * 1.4, pos.z)
    local gz = chaos.groundZ(p) or pos.z
    local gp = chaos.vec(p.x, p.y, gz + 0.02)
    GRAPHICS._ADD_BLOOD_POOL(gp, true)
    GRAPHICS._ADD_BLOOD_POOL_2(gp, sx, sy, 1.0, true, 1.0, true)
end

chaos.effect{
    name = "Slow Bleeding",
    category = "Player",
    type = "long",
    desc = "You bleed heavily across the floor and body until dropping down to 1 HP.",
    start = function()
        local now = chaos.now()
        nextSplatter, nextDmg, flashUntil = now + 0.1, now + 0.9, 0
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
        if not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) then return end

        if now >= nextSplatter then
            nextSplatter = now + 0.22
            local c = chaos.coords(me)
            GRAPHICS._ADD_BLOOD_POOLS_FOR_PED(me)
            GRAPHICS._ADD_BLOOD_POOLS_FOR_PED_WITH_PARAMS(me, 2.8, 2.8, 1.0, 0)
            dropPool(c, 2.4, 1.9)
            dropPool(c, 1.8, 1.5)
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
