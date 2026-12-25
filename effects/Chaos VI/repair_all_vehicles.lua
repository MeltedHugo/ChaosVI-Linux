chaos.effect{
    name = "Repair All Vehicles",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Every vehicle around you, yours too, is good as new.",
    start = function()
        local list = chaos.nearbyVehicles(80, 40)
        local mine = chaos.vehicle()
        if mine then list[#list + 1] = mine end
        for _, v in ipairs(list) do
            if v:exists() then VEHICLE.SET_VEHICLE_FIXED(v) end
        end
    end,
}
