-- Sets your current vehicle on fire and damages its engine.
chaos.effect{
    name = "Ignite Car",
    category = "Vehicles",
    metaCategory = "Certainly Deadly",
    type = "instant",
    desc = "Your vehicle bursts into flames.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function()
        local v = chaos.vehicle()
        if not v or not v:exists() then return end
        FIRE.START_ENTITY_FIRE(v, 0.0, 0, 0)
        VEHICLE.SET_VEHICLE_ENGINE_HEALTH(v, 50.0)
    end,
}
