-- Holds the vehicle horn down every frame while you're in a vehicle.
chaos.effect{
    name = "Stuck Horn",
    category = "Vehicles",
    metaCategory = "Annoying",
    type = "short",
    desc = "Your vehicle's horn won't stop blaring.",
    usable = function() return chaos.vehicle() ~= nil end,
    tick = function()
        if chaos.vehicle() then PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_HORN", 1.0) end
    end,
}
