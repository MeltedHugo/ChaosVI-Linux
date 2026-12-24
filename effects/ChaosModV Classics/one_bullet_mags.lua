-- Forces a reload immediately after every single shot fired from a firearm.
local reloadUntil, gunGroups = 0, nil

local function isGun(w)
    if not w or w == 0 or not WEAPON.IS_WEAPON_VALID(w) then return false end
    if WEAPON.IS_WEAPON_MELEE_WEAPON(w) or WEAPON._IS_WEAPON_BINOCULARS(w)
        or WEAPON._IS_WEAPON_KIT(w) or WEAPON._IS_WEAPON_KIT_2(w)
        or WEAPON._IS_WEAPON_THROWABLE(w) then return false end
    if not gunGroups then
        gunGroups = {}
        for _, g in ipairs({"GROUP_PISTOL", "GROUP_REVOLVER", "GROUP_SMG", "GROUP_RIFLE", "GROUP_MG", "GROUP_SHOTGUN", "GROUP_SNIPER", "GROUP_HEAVY"}) do
            gunGroups[chaos.joaat(g)] = true
        end
    end
    return gunGroups[WEAPON.GET_WEAPONTYPE_GROUP(w)] == true
end

chaos.effect{
    name = "One Bullet Mags",
    category = "Player",
    type = "short",
    desc = "Forces you to reload after every single bullet fired.",
    start = function() reloadUntil = 0 end,
    tick = function()
        local me = chaos.player()
        if not me:exists() then return end
        local w = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me)
        if not isGun(w) then return end
        local now = chaos.now()
        if PED.IS_PED_SHOOTING(me) and now >= reloadUntil then
            reloadUntil = now + 0.45
            WEAPON.MAKE_PED_RELOAD(me)
        end
        if now < reloadUntil or PED.IS_PED_RELOADING(me) then
            PLAYER.DISABLE_PLAYER_FIRING(PLAYER.GET_PLAYER_INDEX(), true)
            PAD.DISABLE_CONTROL_ACTION(0, "INPUT_ATTACK", true)
        end
    end,
    stop = function()
        reloadUntil = 0
        PLAYER.DISABLE_PLAYER_FIRING(PLAYER.GET_PLAYER_INDEX(), false)
    end,
}
