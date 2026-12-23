chaos.effect{
    name = "Turbo Boost",
    category = "Vehicles",
    type = "instant",
    desc = "Your vehicle shoots forward.",
    start = function() VEHICLE.SET_VEHICLE_FORWARD_SPEED(chaos.vehicle(), 55.0, false) end,
}
