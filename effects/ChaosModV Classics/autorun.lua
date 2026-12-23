-- Forces forward movement on foot and throttle in vehicles every frame, disabling reverse/walk-back.
chaos.effect{
    name = "Autorun",
    category = "Player",
    type = "short",
    desc = "You never stop moving forward.",
    tick = function()
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_MOVE_DOWN_ONLY", true)
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_MOVE_UP_ONLY", 1.0)
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_ACCELERATE", 1.0)
    end,
}
