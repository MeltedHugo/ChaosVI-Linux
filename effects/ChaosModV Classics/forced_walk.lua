-- Forces slow walking on foot by disabling sprint and capping move stick input.
chaos.effect{
    name = "Forced Walk",
    category = "Player",
    metaCategory = "Difficult",
    type = "long",
    desc = "No running on foot — slow stroll only.",
    usable = function() return chaos.vehicle() == nil end,
    tick = function()
        if chaos.vehicle() then return end
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_SPRINT", true)
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_JUMP", true)
        local ud = PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_UD")
        local lr = PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_LR")
        if math.abs(ud) > 0.35 then PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_MOVE_UD", ud > 0 and 0.35 or -0.35) end
        if math.abs(lr) > 0.35 then PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_MOVE_LR", lr > 0 and 0.35 or -0.35) end
    end,
}
