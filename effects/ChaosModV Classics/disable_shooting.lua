-- Completely disables firing guns, melee attacks, and throwing explosives while active.
local controls = {
    "INPUT_ATTACK", "INPUT_ATTACK2", "INPUT_MELEE_ATTACK_LIGHT", "INPUT_MELEE_ATTACK_HEAVY",
    "INPUT_MELEE_ATTACK_ALTERNATE", "INPUT_MELEE_ATTACK1", "INPUT_MELEE_ATTACK2",
    "INPUT_THROW_GRENADE", "INPUT_VEH_ATTACK", "INPUT_VEH_ATTACK2",
    "INPUT_VEH_PASSENGER_ATTACK", "INPUT_VEH_FLY_ATTACK", "INPUT_VEH_FLY_ATTACK2",
}

chaos.effect{
    name = "Disable Shooting",
    category = "Player",
    type = "long",
    desc = "Guns, melee attacks, and grenades will not fire.",
    tick = function()
        PLAYER.DISABLE_PLAYER_FIRING(PLAYER.GET_PLAYER_INDEX(), true)
        for _, c in ipairs(controls) do
            PAD.DISABLE_CONTROL_ACTION(0, c, true)
            PAD.DISABLE_CONTROL_ACTION(2, c, true)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, c, 0.0)
        end
    end,
    stop = function()
        PLAYER.DISABLE_PLAYER_FIRING(PLAYER.GET_PLAYER_INDEX(), false)
    end,
}
