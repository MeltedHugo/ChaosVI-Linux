-- Deals 33 points of health damage to the player immediately.
chaos.effect{
    name = "Take Damage",
    category = "Player",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "Ouch — loses 33 HP.",
    start = function()
        if chaos.godMode() then return end
        local me = chaos.player()
        if not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) then return end
        local hp = ENTITY.GET_ENTITY_HEALTH(me)
        ENTITY.SET_ENTITY_HEALTH(me, math.max(0, hp - 33), nil, false, false)
    end,
}
