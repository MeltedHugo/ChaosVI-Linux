-- Forces forward running/sprinting on foot only (does nothing inside vehicles).
chaos.effect{
    name = "Autorun",
    category = "Player",
    metaCategory = "Difficult",
    type = "short",
    desc = "You never stop sprinting forward on foot.",
    usable = function() return chaos.vehicle() == nil end,
    tick = function()
        if chaos.vehicle() then return end
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_MOVE_DOWN_ONLY", true)
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_MOVE_UD", -1.0)
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_MOVE_UP_ONLY", 1.0)
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_SPRINT", 1.0)
    end,
}
