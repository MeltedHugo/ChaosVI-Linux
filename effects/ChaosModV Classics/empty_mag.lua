-- Empties the magazine clip of your carried weapons without deleting the weapons themselves.
chaos.effect{
    name = "Empty Mag",
    category = "Player",
    type = "instant",
    desc = "Your current gun's magazine suddenly clicks empty.",
    start = function()
        local me = chaos.player()
        if not me:exists() then return end
        local best = WEAPON.GET_BEST_PED_WEAPON(me, false, false)
        if best and best ~= 0 and WEAPON.IS_WEAPON_VALID(best) then
            WEAPON.SET_AMMO_IN_CLIP(me, best, 0)
        end
        for _, w in ipairs(chaos.weapons()) do
            if WEAPON.IS_WEAPON_VALID(w.hash) and WEAPON.IS_PED_CARRYING_WEAPON(me, w.hash) then
                WEAPON.SET_AMMO_IN_CLIP(me, w.hash, 0)
            end
        end
    end,
}
