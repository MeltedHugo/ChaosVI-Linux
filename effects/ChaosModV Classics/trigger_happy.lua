-- Equips a firearm (or gives a pistol if you don't have one), grants infinite ammo while active, and fires continuously.
local active, frame, nextRefill = false, 0, 0

local function findPistol()
    local pistolGrp = chaos.joaat("GROUP_PISTOL")
    local revGrp = chaos.joaat("GROUP_REVOLVER")
    local fallback
    for _, w in ipairs(chaos.weapons()) do
        if WEAPON.IS_WEAPON_VALID(w.hash) then
            local grp = WEAPON.GET_WEAPONTYPE_GROUP(w.hash)
            if grp == pistolGrp then return w.hash end
            if not fallback and grp == revGrp then fallback = w.hash end
        end
    end
    return fallback
end

local function isGun(w)
    if not w or w == 0 or not WEAPON.IS_WEAPON_VALID(w) then return false end
    local g = WEAPON.GET_WEAPONTYPE_GROUP(w)
    return g ~= 0 and g ~= chaos.joaat("GROUP_UNARMED") and g ~= chaos.joaat("GROUP_MELEE")
        and g ~= chaos.joaat("GROUP_THROWN")
end

chaos.effect{
    name = "Trigger Happy",
    category = "Player",
    type = "short",
    desc = "Equips a gun (or gives you a pistol) with infinite ammo and won't let you stop firing.",
    start = function()
        active, frame, nextRefill = true, 0, 0
        local me = chaos.player()
        if not me:exists() then return end
        WEAPON.SET_PED_INFINITE_AMMO(me, true, 0)
        if WEAPON.IS_PED_ARMED(me, 4) then return end
        local best = WEAPON.GET_BEST_PED_WEAPON(me, false, false)
        if isGun(best) then
            WEAPON.SET_CURRENT_PED_WEAPON(me, best, true, 0, true, false, 0)
            return
        end
        local pistol = findPistol()
        if pistol then
            chaos.run(function()
                local p = chaos.player()
                if active and p:exists() and chaos.giveWeapon(p, pistol) and active and p:exists() then
                    WEAPON.SET_PED_INFINITE_AMMO(p, true, 0)
                    WEAPON.SET_CURRENT_PED_WEAPON(p, pistol, true, 0, true, false, 0)
                end
            end)
        end
    end,
    tick = function()
        local me = chaos.player()
        if not me:exists() then return end
        local now = chaos.now()
        if now >= nextRefill then
            nextRefill = now + 0.4
            WEAPON.SET_PED_INFINITE_AMMO(me, true, 0)
            WEAPON._REFILL_AMMO_IN_CURRENT_PED_WEAPON(me)
        end
        if not WEAPON.IS_PED_ARMED(me, 4) then return end
        frame = (frame + 1) % 8
        if frame < 5 then
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_AIM", 1.0)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_ATTACK", 1.0)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_ATTACK", 1.0)
        end
    end,
    stop = function()
        active = false
        local me = chaos.player()
        if me:exists() then WEAPON.SET_PED_INFINITE_AMMO(me, false, 0) end
    end,
}
