-- Causes periodic blood squirts/pools while slowly draining health down to 1 HP (never kills you).
local nextTick, nextPool = 0, 0

chaos.effect{
    name = "Slow Bleeding",
    category = "Player",
    type = "long",
    desc = "You bleed visibly with blood effects until dropping down to 1 HP.",
    start = function() nextTick, nextPool = chaos.now() + 1.0, 0 end,
    tick = function()
        local now = chaos.now()
        if now < nextTick then return end
        nextTick = now + 1.1
        local me = chaos.player()
        if not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) then return end
        PED.APPLY_PED_BLOOD_DAMAGE_BY_ZONE(me, 0.0, 0.5, 0.5, 1.0)
        if now >= nextPool then
            nextPool = now + 2.2
            GRAPHICS._ADD_BLOOD_POOLS_FOR_PED(me)
        end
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
