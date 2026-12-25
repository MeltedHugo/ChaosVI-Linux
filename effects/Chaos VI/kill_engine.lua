chaos.effect{
    name = "Kill Engine",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "instant",
    desc = "Your engine dies.",
    start = function()
        local v = chaos.vehicle()
        if not v then return end
        VEHICLE.SET_VEHICLE_ENGINE_HEALTH(v, 0.0)
        VEHICLE.SET_VEHICLE_ENGINE_ON(v, false, true, false)
    end,
}
