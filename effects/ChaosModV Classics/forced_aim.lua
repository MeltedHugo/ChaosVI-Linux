-- Forces aim input every frame via SET_CONTROL_VALUE_NEXT_FRAME (automatically ends when stopped).
chaos.effect{
    name = "Forced Aim",
    category = "Player",
    type = "short",
    desc = "You can't stop aiming.",
    tick = function()
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_AIM", 1.0)
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_AIM", 1.0)
    end,
}
