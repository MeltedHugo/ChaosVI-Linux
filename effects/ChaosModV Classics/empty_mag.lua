-- Empties the magazine clip of your held and carried weapons without permanently deleting reserve ammo.
chaos.effect{
    name = "Empty Mag",
    category = "Player",
    type = "instant",
    desc = "Your current gun's magazine suddenly clicks empty.",
    start = function()
        local me = chaos.player()
        if not me:exists() then return end
        local held = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me)
        if held and held ~= 0 then WEAPON.SET_AMMO_IN_CLIP(me, held, 0) end
        local best = WEAPON.GET_BEST_PED_WEAPON(me, false, false)
        if best and best ~= 0 and WEAPON.IS_WEAPON_VALID(best) then
            WEAPON.SET_AMMO_IN_CLIP(me, best, 0)
        end
        local carriedGun
        for _, w in ipairs(chaos.weapons()) do
            if WEAPON.IS_PED_CARRYING_WEAPON(me, w.hash) then
                WEAPON.SET_AMMO_IN_CLIP(me, w.hash, 0)
                if not carriedGun and not WEAPON.IS_WEAPON_MELEE_WEAPON(w.hash) then carriedGun = w.hash end
            end
        end
        local target = (held and held ~= 0) and held or ((best and best ~= 0) and best or carriedGun)
        if target and target ~= 0 and not WEAPON.IS_WEAPON_MELEE_WEAPON(target) then
            local ammo = WEAPON.GET_PED_AMMO_TYPE_FROM_WEAPON(me, target)
            if ammo and ammo ~= 0 then
                local total = WEAPON.GET_PED_AMMO_BY_TYPE(me, ammo)
                if total and total > 0 then
                    chaos.run(function()
                        local p = chaos.player()
                        if not p:exists() then return end
                        WEAPON.SET_PED_AMMO_BY_TYPE(p, ammo, 0, 0)
                        chaos.wait(0)
                        if not p:exists() then return end
                        WEAPON.SET_PED_AMMO_BY_TYPE(p, ammo, total, 0)
                        WEAPON.MAKE_PED_RELOAD(p)
                    end)
                end
            else
                WEAPON.MAKE_PED_RELOAD(me)
            end
        end
    end,
}
