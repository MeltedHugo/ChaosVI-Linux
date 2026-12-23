-- Empties the loaded magazine clip of your currently held / best weapon without wiping reserve unless SET_AMMO_IN_CLIP fails.
chaos.effect{
    name = "Empty Mag",
    category = "Player",
    type = "instant",
    desc = "Your current gun's magazine suddenly clicks empty.",
    start = function()
        local me = chaos.player()
        if not me:exists() then return end
        local held = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me)
        local best = WEAPON.GET_BEST_PED_WEAPON(me, false, false)
        local okHeld = (held and held ~= 0) and WEAPON.SET_AMMO_IN_CLIP(me, held, 0) or false
        local okBest = (best and best ~= 0 and best ~= held) and WEAPON.SET_AMMO_IN_CLIP(me, best, 0) or false
        local target = (held and held ~= 0) and held or best
        local ammo, total = 0, -1
        if target and target ~= 0 and not WEAPON.IS_WEAPON_MELEE_WEAPON(target) then
            ammo = WEAPON.GET_PED_AMMO_TYPE_FROM_WEAPON(me, target)
            if ammo and ammo ~= 0 then total = WEAPON.GET_PED_AMMO_BY_TYPE(me, ammo) end
            if not okHeld and not okBest and ammo and ammo ~= 0 then
                WEAPON.SET_PED_AMMO_BY_TYPE(me, ammo, 0, 0)
            elseif total and total > 0 then
                WEAPON.MAKE_PED_RELOAD(me)
            end
        end
        chaos.log(string.format("Empty Mag: held=0x%X best=0x%X okHeld=%s okBest=%s ammo=0x%X total=%d",
            held or 0, best or 0, tostring(okHeld), tostring(okBest), ammo or 0, total or -1))
    end,
}
