-- Knocked out into ragdoll for 2 seconds whenever you take damage on foot.
local prevHp, cooldown = 0, 0

chaos.effect{
    name = "Ragdoll on Damage",
    category = "Player",
    metaCategory = "Difficult",
    type = "long",
    desc = "Any damage you take knocks you straight into ragdoll.",
    start = function()
        local me = chaos.player()
        prevHp = me:exists() and ENTITY.GET_ENTITY_HEALTH(me) or 0
        cooldown = 0
    end,
    tick = function()
        local me = chaos.player()
        if not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) then prevHp = 0; return end
        local hp = ENTITY.GET_ENTITY_HEALTH(me)
        local now = chaos.now()
        if prevHp > 0 and hp < prevHp and now >= cooldown and not chaos.vehicle() and not chaos.knockedOut() then
            cooldown = now + 2.5
            chaos.knockOut(2.0)
        end
        prevHp = hp
    end,
    stop = function() prevHp, cooldown = 0, 0 end,
}
