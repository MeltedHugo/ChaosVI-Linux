-- Forces you to holster / switch to unarmed.
chaos.effect{
    name = "Switch to Unarmed",
    category = "Player",
    metaCategory = "Difficult",
    type = "instant",
    desc = "Puts your weapon away immediately.",
    start = function()
        local me = chaos.player()
        if not me:exists() then return end
        local unarmed = WEAPON._GET_DEFAULT_UNARMED_WEAPON_HASH(me)
        if unarmed and unarmed ~= 0 then
            WEAPON.SET_CURRENT_PED_WEAPON(me, unarmed, true, 0, false, false, 0)
        end
    end,
}
