-- Coats your current vehicle in maximum dirt and heavy mud (trying normalized 1.0 mud without wet sheen).
local function applyFilth(v)
    if not v or not v:exists() then return end
    VEHICLE._SET_VEHICLE_WET_LEVEL(v, 0.0)
    VEHICLE.SET_VEHICLE_DIRT_LEVEL(v, 15.0)
    VEHICLE._SET_VEHICLE_MUD_LEVEL(v, 1.0)
end

chaos.effect{
    name = "Make Car Dirty",
    category = "Vehicles",
    metaCategory = "Annoying",
    type = "instant",
    desc = "Coats your vehicle in heavy mud and maximum dirt.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function()
        local v = chaos.vehicle()
        if not v or not v:exists() then return end
        applyFilth(v)
        chaos.run(function()
            for _ = 1, 5 do
                chaos.wait(0)
                applyFilth(v)
            end
        end)
    end,
}
