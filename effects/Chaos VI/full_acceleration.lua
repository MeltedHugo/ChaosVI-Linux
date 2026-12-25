-- Speeds your vehicle up by 14 m/s every second, up to 70 m/s, whenever it's on the ground.
chaos.effect{
    name = "Full Acceleration",
    category = "Vehicles",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "Your vehicle won't stop speeding up.",
    tick = function(dt)
        local v = chaos.vehicle()
        if not v or ENTITY.IS_ENTITY_IN_AIR(v) then return end
        local speed = ENTITY.GET_ENTITY_SPEED(v)
        if speed < 70 then VEHICLE.SET_VEHICLE_FORWARD_SPEED(v, math.min(70, speed + dt * 14), false) end
    end,
}
