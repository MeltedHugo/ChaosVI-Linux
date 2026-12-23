-- Actively draws/equips a firearm (or gives a pistol if you have none), grants infinite ammo while active, and keeps firing.
local preferredPistols = {0x7F0243FE, 0xBA5C92A6, 0xC79AFBE5, 0x3AE85D33, 0x79ED8F18, 0x8FC7EF8A, 0xB6617F6E}
local active, giving, chosenGun, frame, nextRefill = false, false, nil, 0, 0

local function isGun(w)
    if not w or w == 0 then return false end
    local g = WEAPON.GET_WEAPONTYPE_GROUP(w)
    return g ~= 0 and g ~= chaos.joaat("GROUP_UNARMED") and g ~= chaos.joaat("GROUP_MELEE")
        and g ~= chaos.joaat("GROUP_THROWN") and g ~= chaos.joaat("GROUP_PETROLCAN")
        and g ~= chaos.joaat("GROUP_FIREEXTINGUISHER") and g ~= chaos.joaat("GROUP_PARACHUTE")
end

local function pickCarriedGun(me)
    local best = WEAPON.GET_BEST_PED_WEAPON(me, false, false)
    if isGun(best) and WEAPON.IS_PED_CARRYING_WEAPON(me, best) then return best end
    for _, w in ipairs(chaos.weapons()) do
        if isGun(w.hash) and WEAPON.IS_PED_CARRYING_WEAPON(me, w.hash) then return w.hash end
    end
end

local function equipGun(me, w)
    if not w or w == 0 then return false end
    WEAPON.SET_CURRENT_PED_WEAPON(me, w, true, 0, false, false, 0)
    return true
end

local function pistolCandidates()
    local list, seen = {}, {}
    for _, h in ipairs(preferredPistols) do
        list[#list + 1] = h
        seen[h] = true
    end
    local pistolGrp, revGrp = chaos.joaat("GROUP_PISTOL"), chaos.joaat("GROUP_REVOLVER")
    for _, w in ipairs(chaos.weapons()) do
        if not seen[w.hash] and WEAPON.IS_WEAPON_VALID(w.hash) then
            local grp = WEAPON.GET_WEAPONTYPE_GROUP(w.hash)
            if grp == pistolGrp or grp == revGrp then
                list[#list + 1] = w.hash
                seen[w.hash] = true
            end
        end
    end
    return list
end

local function ensureWeaponAsync()
    if giving then return end
    giving = true
    chaos.run(function()
        local p = chaos.player()
        if active and p:exists() then
            for _, h in ipairs(pistolCandidates()) do
                if not active or not p:exists() then break end
                if chaos.giveWeapon(p, h) and active and p:exists() and WEAPON.IS_PED_CARRYING_WEAPON(p, h) then
                    chosenGun = h
                    WEAPON.SET_PED_INFINITE_AMMO(p, true, 0)
                    equipGun(p, h)
                    break
                end
            end
        end
        giving = false
    end)
end

chaos.effect{
    name = "Trigger Happy",
    category = "Player",
    type = "short",
    desc = "Equips a gun (or gives you a pistol) with infinite ammo and won't let you stop firing.",
    start = function()
        active, giving, chosenGun, frame, nextRefill = true, false, nil, 0, 0
        local me = chaos.player()
        if not me:exists() then return end
        WEAPON.SET_PED_INFINITE_AMMO(me, true, 0)
        local held = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me)
        local holstered = WEAPON._IS_PED_CURRENT_WEAPON_HOLSTERED(me)
        if not holstered and isGun(held) then
            chosenGun = held
            return
        end
        local carried = pickCarriedGun(me)
        if carried then
            chosenGun = carried
            equipGun(me, carried)
            return
        end
        ensureWeaponAsync()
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
        local held = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me)
        local holstered = WEAPON._IS_PED_CURRENT_WEAPON_HOLSTERED(me)
        if holstered or not isGun(held) then
            if chosenGun and WEAPON.IS_PED_CARRYING_WEAPON(me, chosenGun) then
                equipGun(me, chosenGun)
            else
                local carried = pickCarriedGun(me)
                if carried then
                    chosenGun = carried
                    equipGun(me, carried)
                elseif not giving then
                    ensureWeaponAsync()
                end
            end
        else
            chosenGun = held
        end
        frame = (frame + 1) % 4
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_AIM", 1.0)
        if chaos.vehicle() then PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_AIM", 1.0) end
        if frame ~= 0 then
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_ATTACK", 1.0)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_ATTACK", 1.0)
        end
    end,
    stop = function()
        active, giving, chosenGun = false, false, nil
        local me = chaos.player()
        if me:exists() then WEAPON.SET_PED_INFINITE_AMMO(me, false, 0) end
    end,
}
