-- Disables aiming weapons on foot and inside vehicles.
local controls = {"INPUT_AIM", "INPUT_ACCURATE_AIM", "INPUT_VEH_AIM", "INPUT_VEH_PASSENGER_AIM"}

chaos.effect{
    name = "Disable Aiming",
    category = "Player",
    metaCategory = "Difficult",
    type = "long",
    desc = "Hip-fire only — aiming is disabled.",
    tick = function()
        for _, c in ipairs(controls) do PAD.DISABLE_CONTROL_ACTION(0, c, true) end
    end,
}
