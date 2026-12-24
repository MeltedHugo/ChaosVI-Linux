-- Forces the camera to constantly look behind you while blocking aim so it never jitters.
chaos.effect{
    name = "Forced Look Behind",
    category = "Player",
    type = "short",
    desc = "You can't stop looking behind you.",
    tick = function()
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_AIM", true)
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_ACCURATE_AIM", true)
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_VEH_AIM", true)
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_VEH_PASSENGER_AIM", true)
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_LOOK_BEHIND", 1.0)
        if chaos.vehicle() then PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_LOOK_BEHIND", 1.0) end
    end,
}
