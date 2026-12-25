-- Every second, every tire of every vehicle within 120 m (up to 60), yours too, bursts. They stay flat afterwards.
local nextPop = 0

chaos.effect{
    name = "Pop Tires of Every Vehicle",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "Every tire of every vehicle around you bursts, yours too, and keeps bursting on any that comes near.",
    start = function() nextPop = 0 end,
    tick = function()
        if chaos.now() < nextPop then return end
        nextPop = chaos.now() + 1.0
        local list = chaos.vehiclesWide(120, 60)
        local mine = chaos.vehicle()
        if mine then list[#list + 1] = mine end
        for _, v in ipairs(list) do
            if v:exists() then
                for wheel = 0, 5 do VEHICLE.SET_VEHICLE_TYRE_BURST(v, wheel, true, 1000.0) end
            end
        end
    end,
}
