-- Completely disables shooting, melee attacks, weapon switching, and vehicle weapons while active.
local controls = {
    "INPUT_ATTACK", "INPUT_ATTACK2", "INPUT_MELEE_ATTACK_LIGHT", "INPUT_MELEE_ATTACK_HEAVY",
    "INPUT_MELEE_ATTACK_ALTERNATE", "INPUT_MELEE_ATTACK1", "INPUT_MELEE_ATTACK2",
    "INPUT_THROW_GRENADE", "INPUT_DETONATE",
    "INPUT_VEH_ATTACK", "INPUT_VEH_ATTACK2", "INPUT_VEH_PASSENGER_ATTACK",
    "INPUT_VEH_FLY_ATTACK", "INPUT_VEH_FLY_ATTACK2", "INPUT_VEH_DROP_PROJECTILE",
    "INPUT_SELECT_WEAPON", "INPUT_NEXT_WEAPON", "INPUT_PREV_WEAPON",
    "INPUT_SELECT_NEXT_WEAPON", "INPUT_SELECT_PREV_WEAPON", "INPUT_OPEN_WHEEL_MENU",
    "INPUT_WEAPON_WHEEL_NEXT", "INPUT_WEAPON_WHEEL_PREV",
    "INPUT_VEH_SELECT_NEXT_WEAPON", "INPUT_VEH_SELECT_PREV_WEAPON",
}

local savedWeapon = nil

chaos.effect{
    name = "Disable Shooting",
    category = "Player",
    metaCategory = "Difficult",
    type = "long",
    desc = "Guns, melee attacks, explosives, and vehicle weapons will not fire.",
    start = function()
        savedWeapon = nil
        local me = chaos.player()
        if not me:exists() then return end
        local held = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me)
        local unarmed = WEAPON._GET_DEFAULT_UNARMED_WEAPON_HASH(me)
        if held and held ~= 0 and held ~= unarmed then savedWeapon = held end
    end,
    tick = function()
        local pid = PLAYER.GET_PLAYER_INDEX()
        PLAYER.DISABLE_PLAYER_FIRING(pid, true)
        for _, c in ipairs(controls) do
            PAD.DISABLE_CONTROL_ACTION(0, c, true)
            PAD.DISABLE_CONTROL_ACTION(1, c, true)
            PAD.DISABLE_CONTROL_ACTION(2, c, true)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, c, 0.0)
        end
        local me = chaos.player()
        if not me:exists() then return end
        WEAPON.SET_PED_CHANCE_OF_FIRING_BLANKS(me, 1.0, 1.0)
        if not chaos.vehicle() then
            local unarmed = WEAPON._GET_DEFAULT_UNARMED_WEAPON_HASH(me)
            local held = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me)
            if unarmed and unarmed ~= 0 and held ~= unarmed then
                WEAPON.SET_CURRENT_PED_WEAPON(me, unarmed, true, 0, false, false, 0)
            end
        end
        if PED.IS_PED_SHOOTING(me) then TASK.CLEAR_PED_TASKS(me) end
    end,
    stop = function()
        PLAYER.DISABLE_PLAYER_FIRING(PLAYER.GET_PLAYER_INDEX(), false)
        local me = chaos.player()
        if me:exists() then
            WEAPON.SET_PED_CHANCE_OF_FIRING_BLANKS(me, 0.0, 0.0)
            if savedWeapon and not chaos.vehicle() and WEAPON.IS_WEAPON_VALID(savedWeapon) then
                WEAPON.SET_CURRENT_PED_WEAPON(me, savedWeapon, true, 0, false, false, 0)
            end
        end
        savedWeapon = nil
    end,
}
