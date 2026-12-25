-- Restricts combat to melee weapons; gives a baseball bat if you have no melee weapon.
local batHash, active, giving, lastSwitch = 0x185AE7B8, false, false, 0

local function findCarriedMelee(me)
    if WEAPON.IS_WEAPON_VALID(batHash) and WEAPON.IS_PED_CARRYING_WEAPON(me, batHash) then return batHash end
    for _, w in ipairs(chaos.weapons()) do
        if WEAPON.IS_WEAPON_VALID(w.hash) and WEAPON.IS_WEAPON_MELEE_WEAPON(w.hash) and WEAPON.IS_PED_CARRYING_WEAPON(me, w.hash) then
            return w.hash
        end
    end
end

chaos.effect{
    name = "Caveman Combat",
    category = "Player",
    metaCategory = "Difficult",
    type = "short",
    desc = "Melee weapons only — firearms are disabled.",
    start = function()
        active, giving, lastSwitch = true, false, 0
        local me = chaos.player()
        if not me:exists() then return end
        local m = findCarriedMelee(me)
        if m then
            WEAPON.SET_CURRENT_PED_WEAPON(me, m, true, 0, false, false, 0)
        else
            giving = true
            chaos.run(function()
                local p = chaos.player()
                if active and p:exists() and chaos.giveWeapon(p, batHash) and active and p:exists() then
                    WEAPON.SET_CURRENT_PED_WEAPON(p, batHash, true, 0, false, false, 0)
                end
                giving = false
            end)
        end
    end,
    tick = function()
        local me = chaos.player()
        if not me:exists() then return end
        local held = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me)
        local meleeOk = held == WEAPON._GET_DEFAULT_UNARMED_WEAPON_HASH(me)
            or (WEAPON.IS_WEAPON_VALID(held) and WEAPON.IS_WEAPON_MELEE_WEAPON(held))
        if not meleeOk then
            PAD.DISABLE_CONTROL_ACTION(0, "INPUT_ATTACK", true)
            PAD.DISABLE_CONTROL_ACTION(0, "INPUT_ATTACK2", true)
            PAD.DISABLE_CONTROL_ACTION(0, "INPUT_AIM", true)
            PAD.DISABLE_CONTROL_ACTION(0, "INPUT_VEH_ATTACK", true)
            PAD.DISABLE_CONTROL_ACTION(0, "INPUT_VEH_AIM", true)
            local now = chaos.now()
            if now >= lastSwitch then
                lastSwitch = now + 0.4
                local m = findCarriedMelee(me) or WEAPON._GET_DEFAULT_UNARMED_WEAPON_HASH(me)
                if m and m ~= 0 then WEAPON.SET_CURRENT_PED_WEAPON(me, m, true, 0, false, false, 0) end
            end
        end
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_THROW_GRENADE", true)
    end,
    stop = function() active = false end,
}
