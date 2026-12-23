-- Disables far artificial lights and turns off nearby traffic headlights; restored cleanly on stop.
local nextScan, dimmed = 0, {}

chaos.effect{
    name = "Lights Out",
    category = "World",
    type = "long",
    desc = "City streetlights and headlights go dark.",
    start = function()
        nextScan, dimmed = 0, {}
        GRAPHICS._DISABLE_FAR_ARTIFICIAL_LIGHTS(true)
    end,
    tick = function()
        GRAPHICS._DISABLE_FAR_ARTIFICIAL_LIGHTS(true)
        local now = chaos.now()
        if now < nextScan then return end
        nextScan = now + 0.5
        local list = chaos.nearbyVehicles(100, 32)
        local mine = chaos.vehicle()
        if mine then list[#list + 1] = mine end
        for _, v in ipairs(list) do
            if v:exists() and (v == mine or not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v)) then
                VEHICLE.SET_VEHICLE_LIGHTS(v, 1)
                dimmed[tostring(v)] = v
            end
        end
    end,
    stop = function()
        GRAPHICS._DISABLE_FAR_ARTIFICIAL_LIGHTS(false)
        for _, v in pairs(dimmed) do
            if v:exists() then VEHICLE.SET_VEHICLE_LIGHTS(v, 0) end
        end
        dimmed = {}
    end,
}
