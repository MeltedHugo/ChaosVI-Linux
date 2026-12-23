-- Disables vehicle brake and handbrake inputs every frame.
local controls = {"INPUT_VEH_BRAKE", "INPUT_VEH_HANDBRAKE"}

chaos.effect{
    name = "Brake Failure",
    category = "Vehicles",
    type = "short",
    desc = "Your vehicle's brakes stop working.",
    usable = function() return chaos.vehicle() ~= nil end,
    tick = function()
        if not chaos.vehicle() then return end
        for _, c in ipairs(controls) do PAD.DISABLE_CONTROL_ACTION(0, c, true) end
    end,
}
