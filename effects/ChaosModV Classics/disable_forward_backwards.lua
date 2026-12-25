-- Disables forward/backward movement and vehicle throttle/brake.
local controls = {
    "INPUT_MOVE_UD", "INPUT_MOVE_UP_ONLY", "INPUT_MOVE_DOWN_ONLY",
    "INPUT_VEH_ACCELERATE", "INPUT_VEH_BRAKE", "INPUT_VEH_MOVE_UD",
}

chaos.effect{
    name = "Disable Forward/Backwards Movement",
    category = "Player",
    metaCategory = "Difficult",
    type = "short",
    desc = "No moving forward or backward (or accelerating/braking).",
    tick = function()
        for _, c in ipairs(controls) do PAD.DISABLE_CONTROL_ACTION(0, c, true) end
    end,
}
