-- Forces you to drop whatever weapon you are currently holding.
chaos.effect{
    name = "Drop Current Weapon",
    category = "Player",
    metaCategory = "Difficult",
    type = "instant",
    desc = "You drop the weapon in your hands.",
    start = function()
        local me = chaos.player()
        if not me:exists() then return end
        if WEAPON.IS_PED_ARMED(me, 7) then
            WEAPON.MAKE_PED_DROP_WEAPON(me, true, 0, false, false)
        end
    end,
}
