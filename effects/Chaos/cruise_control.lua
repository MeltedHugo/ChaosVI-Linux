-- Forces your vehicle forward at a constant 36 km/h (10 m/s).
chaos.effect{
    name = "Cruise Control",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "Locks your vehicle's speed at a steady 36 km/h (22 mph).",
    usable = function() return chaos.vehicle() ~= nil end,
    tick = function()
        local v = chaos.vehicle()
        if not v or not v:exists() or ENTITY.IS_ENTITY_IN_AIR(v) then return end
        VEHICLE.SET_VEHICLE_FORWARD_SPEED(v, 10.0, false)
    end,
}
