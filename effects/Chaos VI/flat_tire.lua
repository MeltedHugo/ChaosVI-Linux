-- One front or rear wheel (every vehicle has wheels 0, 1, 4 and 5), bulletproof tires included.
local wheels = {0, 1, 4, 5}

chaos.effect{
    name = "Flat Tire",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "instant",
    desc = "One of your vehicle's tires blows out down to the rim.",
    start = function()
        local v = chaos.vehicle()
        if not v then return end
        VEHICLE.SET_VEHICLE_TYRES_CAN_BURST(v, true)
        local id = wheels[math.random(#wheels)]
        VEHICLE.SET_VEHICLE_TYRE_BURST(v, id, true, 1000.0)
        chaos.log("Flat Tire: wheel " .. id)
    end,
}
