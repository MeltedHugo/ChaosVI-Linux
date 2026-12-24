-- Covers your current vehicle in maximum dirt, mud, and grime.
chaos.effect{
    name = "Make Car Dirty",
    category = "Vehicles",
    type = "instant",
    desc = "Coats your vehicle in heavy mud and dirt.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function()
        local v = chaos.vehicle()
        if v and v:exists() then
            VEHICLE.SET_VEHICLE_DIRT_LEVEL(v, 15.0)
            VEHICLE._SET_VEHICLE_MUD_LEVEL(v, 1.0)
            VEHICLE._SET_VEHICLE_WET_LEVEL(v, 0.5)
        end
    end,
}
