chaos.effect{
    name = "Doors Fall Off",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Your vehicle's doors, hood and trunk come off.",
    start = function()
        local v = chaos.vehicle()
        if not v then return end
        for door = 0, 5 do VEHICLE.SET_VEHICLE_DOOR_BROKEN(v, door, false) end
    end,
}
