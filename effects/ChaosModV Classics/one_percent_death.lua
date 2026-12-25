-- Rolls a 1-in-100 chance to kill the player instantly.
chaos.effect{
    name = "1% Chance of Death",
    category = "Player",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "Rolls a 1% chance to drop dead on the spot.",
    start = function()
        local me = chaos.player()
        if not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) then return end
        if math.random(1, 100) == 1 then
            ENTITY.SET_ENTITY_HEALTH(me, 0, nil, false, false)
            chaos.notify("1% Chance of Death: Unlucky!")
        else
            chaos.notify("1% Chance of Death: Survived!")
        end
    end,
}
