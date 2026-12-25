-- Kills the engines of all nearby non-mission traffic vehicles (yours stays running).
chaos.effect{
    name = "Kill Traffic Engines",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Every other vehicle's engine around you dies.",
    start = function()
        local mine = chaos.vehicle()
        for _, v in ipairs(chaos.nearbyVehicles(90, 32)) do
            if v ~= mine and v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
                VEHICLE.SET_VEHICLE_ENGINE_ON(v, false, true, true)
                VEHICLE.SET_VEHICLE_ENGINE_HEALTH(v, 0.0)
            end
        end
    end,
}
