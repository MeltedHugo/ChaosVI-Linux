-- The sprint, jump and dive controls are switched off every frame.
local controls = {"INPUT_SPRINT", "INPUT_JUMP", "INPUT_DIVE"}

chaos.effect{
    name = "No Sprint or Jump",
    category = "Player",
    metaCategory = "Difficult",
    type = "long",
    desc = "You can't run or jump.",
    tick = function()
        for _, c in ipairs(controls) do PAD.DISABLE_CONTROL_ACTION(0, c, true) end
    end,
}
