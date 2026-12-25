-- Washes your current vehicle completely clean.
chaos.effect{
    name = "Clean Car",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Sparkling clean vehicle.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function()
        local v = chaos.vehicle()
        if v and v:exists() then VEHICLE.SET_VEHICLE_DIRT_LEVEL(v, 0.0) end
    end,
}
