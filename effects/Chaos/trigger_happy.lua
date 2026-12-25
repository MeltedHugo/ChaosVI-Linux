-- Strictly draws/equips a real firearm (or gives a pistol if you have none), enables bottomless clips, and keeps firing.
local preferredPistols = {0x7F0243FE, 0xBA5C92A6, 0xC79AFBE5, 0x3AE85D33, 0x79ED8F18, 0x8FC7EF8A, 0xB6617F6E}
local active, giving, chosenGun, nextEquip, nextBullet, loggedArmed, clipSetFor = false, false, nil, 0, 0, false, nil
local gunGroups

local function isGun(w)
    if not w or w == 0 or w == 0xCCCA787D then return false end
    if not WEAPON.IS_WEAPON_VALID(w) then return false end
    if WEAPON.IS_WEAPON_MELEE_WEAPON(w) or WEAPON._IS_WEAPON_BINOCULARS(w)
        or WEAPON._IS_WEAPON_KIT(w) or WEAPON._IS_WEAPON_KIT_2(w)
        or WEAPON._IS_WEAPON_THROWABLE(w) then
        return false
    end
    if not gunGroups then
        gunGroups = {}
        for _, g in ipairs({"GROUP_PISTOL", "GROUP_REVOLVER", "GROUP_SMG", "GROUP_RIFLE", "GROUP_MG", "GROUP_SHOTGUN", "GROUP_SNIPER", "GROUP_HEAVY"}) do
            gunGroups[chaos.joaat(g)] = true
        end
    end
    return gunGroups[WEAPON.GET_WEAPONTYPE_GROUP(w)] == true
end

local function pickCarriedGun(me)
    local best = WEAPON.GET_BEST_PED_WEAPON(me, false, false)
    if isGun(best) and WEAPON.IS_PED_CARRYING_WEAPON(me, best) then return best end
    for _, w in ipairs(chaos.weapons()) do
        if isGun(w.hash) and WEAPON.IS_PED_CARRYING_WEAPON(me, w.hash) then return w.hash end
    end
end

local function equipGun(me, w)
    if not isGun(w) then return false end
    WEAPON.SET_CURRENT_PED_WEAPON(me, w, true, 0, false, false, 0)
    nextEquip = chaos.now() + 1.5
    return true
end

local function pistolCandidates()
    local list, seen = {}, {}
    for _, h in ipairs(preferredPistols) do
        if isGun(h) then
            list[#list + 1] = h
            seen[h] = true
        end
    end
    local pistolGrp, revGrp = chaos.joaat("GROUP_PISTOL"), chaos.joaat("GROUP_REVOLVER")
    for _, w in ipairs(chaos.weapons()) do
        if not seen[w.hash] and isGun(w.hash) then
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
                    clipSetFor = h
                    WEAPON.SET_PED_INFINITE_AMMO_CLIP(p, true)
                    WEAPON.SET_PED_INFINITE_AMMO(p, true, h)
                    equipGun(p, h)
                    chaos.log(string.format("Trigger Happy: gave and equipped firearm 0x%X", h))
                    break
                end
            end
        end
        giving = false
    end)
end

local function aimDir()
    local r = CAM.GET_FINAL_RENDERED_CAM_ROT(2)
    local deg = math.abs(r.x) > 6.4 or math.abs(r.y) > 6.4 or math.abs(r.z) > 6.4
    local k = deg and (math.pi / 180.0) or 1.0
    local px, pz = r.x * k, r.z * k
    local cp = math.cos(px)
    return -math.sin(pz) * cp, math.cos(pz) * cp, math.sin(px)
end

chaos.effect{
    name = "Trigger Happy",
    category = "Player",
    metaCategory = "Difficult",
    type = "short",
    desc = "Equips a gun (or gives you a pistol) with infinite ammo and won't let you stop firing.",
    start = function()
        active, giving, chosenGun, nextEquip, nextBullet, loggedArmed, clipSetFor = true, false, nil, 0, 0, false, nil
        local me = chaos.player()
        if not me:exists() then return end
        local held = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me)
        if WEAPON.IS_PED_ARMED(me, 4) and isGun(held) then
            chosenGun = held
            clipSetFor = held
            WEAPON.SET_PED_INFINITE_AMMO_CLIP(me, true)
            WEAPON.SET_PED_INFINITE_AMMO(me, true, held)
            chaos.log(string.format("Trigger Happy: using held firearm 0x%X", held))
            return
        end
        local carried = pickCarriedGun(me)
        if carried then
            chosenGun = carried
            clipSetFor = carried
            WEAPON.SET_PED_INFINITE_AMMO_CLIP(me, true)
            WEAPON.SET_PED_INFINITE_AMMO(me, true, carried)
            equipGun(me, carried)
            chaos.log(string.format("Trigger Happy: equipped carried firearm 0x%X", carried))
            return
        end
        ensureWeaponAsync()
    end,
    tick = function()
        local me = chaos.player()
        if chaos.inCutscene() or not me:exists() then return end

        local now = chaos.now()
        local armed = WEAPON.IS_PED_ARMED(me, 4)
        local held = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me)
        if armed and isGun(held) then
            if chosenGun ~= held or clipSetFor ~= held then
                chosenGun = held
                clipSetFor = held
                WEAPON.SET_PED_INFINITE_AMMO_CLIP(me, true)
                WEAPON.SET_PED_INFINITE_AMMO(me, true, held)
            end
        elseif now >= nextEquip and not giving then
            if chosenGun and WEAPON.IS_PED_CARRYING_WEAPON(me, chosenGun) then
                equipGun(me, chosenGun)
            else
                local carried = pickCarriedGun(me)
                if carried then
                    chosenGun = carried
                    equipGun(me, carried)
                else
                    ensureWeaponAsync()
                end
            end
        end

        if not armed then return end

        -- Keep aim steady without spamming weapon-state natives; fire via control + direct bullet fallback.
        local okAim = PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_AIM", 1.0)
        if chaos.vehicle() then PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_AIM", 1.0) end
        local okAtk = PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_ATTACK", 1.0)
        if chaos.vehicle() then PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_ATTACK", 1.0) end

        if not loggedArmed then
            loggedArmed = true
            chaos.log(string.format("Trigger Happy: armed=true held=0x%X okAim=%s okAtk=%s shooting=%s",
                held or 0, tostring(okAim), tostring(okAtk), tostring(PED.IS_PED_SHOOTING(me))))
        end

        if not PED.IS_PED_SHOOTING(me) and now >= nextBullet then
            nextBullet = now + 0.16
            local mine = chaos.vehicle() or me
            local c = chaos.coords(me)
            local cam = CAM.GET_FINAL_RENDERED_CAM_COORD()
            local dx, dy, dz = aimDir()
            local muzzle = chaos.vec(c.x + dx * 1.4, c.y + dy * 1.4, c.z + 0.55)
            local target = chaos.vec(cam.x + dx * 120.0, cam.y + dy * 120.0, cam.z + dz * 120.0)
            local gun = isGun(held) and held or chosenGun or 0x362C337E
            MISC.SHOOT_SINGLE_BULLET_BETWEEN_COORDS_IGNORE_ENTITY(
                muzzle, target, 45, true, gun, me, true, 300.0, false, me, mine)
        end
    end,
    stop = function()
        local prev = chosenGun
        active, giving, chosenGun, nextEquip, nextBullet, loggedArmed, clipSetFor = false, false, nil, 0, 0, false, nil
        local me = chaos.player()
        if me:exists() then
            WEAPON.SET_PED_INFINITE_AMMO_CLIP(me, false)
            if prev then WEAPON.SET_PED_INFINITE_AMMO(me, false, prev) end
        end
    end,
}
