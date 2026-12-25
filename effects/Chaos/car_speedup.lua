-- Catapults your current vehicle forward at breakneck speed.
chaos.effect{
    name = "Car Speedup",
    category = "Vehicles",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "Launches your vehicle forward at extreme speed.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function()
        local v = chaos.vehicle()
        if v and v:exists() then VEHICLE.SET_VEHICLE_FORWARD_SPEED(v, 65.0, false) end
    end,
}
