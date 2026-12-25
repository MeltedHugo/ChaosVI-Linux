-- Disables left/right movement and steering.
local controls = {
    "INPUT_MOVE_LR", "INPUT_MOVE_LEFT_ONLY", "INPUT_MOVE_RIGHT_ONLY",
    "INPUT_VEH_MOVE_LR", "INPUT_VEH_MOVE_LEFT_ONLY", "INPUT_VEH_MOVE_RIGHT_ONLY",
}

chaos.effect{
    name = "Disable Left/Right Movement",
    category = "Player",
    metaCategory = "Difficult",
    type = "short",
    desc = "Straight ahead or bust — sideways movement and steering are disabled.",
    tick = function()
        for _, c in ipairs(controls) do PAD.DISABLE_CONTROL_ACTION(0, c, true) end
    end,
}
