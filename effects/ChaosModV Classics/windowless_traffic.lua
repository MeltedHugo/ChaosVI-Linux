-- Removes windows 0-3 on your vehicle and nearby traffic within 80 m (up to 30).
chaos.effect{
    name = "Windowless Traffic",
    category = "Vehicles",
    type = "instant",
    desc = "Every vehicle around you loses its windows.",
    start = function()
        local list = chaos.nearbyVehicles(80, 30)
        local mine = chaos.vehicle()
        if mine then list[#list + 1] = mine end
        for _, v in ipairs(list) do
            if v:exists() and (v == mine or not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v)) then
                for w = 0, 3 do VEHICLE.REMOVE_VEHICLE_WINDOW(v, w) end
            end
        end
    end,
}
