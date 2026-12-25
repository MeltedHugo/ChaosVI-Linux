-- Disables far artificial lights, traffic headlights, interior lights, neons and police light bars; restored on stop.
local nextScan, dimmed = 0, {}

chaos.effect{
    name = "Lights Out",
    category = "World",
    metaCategory = "Difficult",
    type = "long",
    desc = "City streetlights, headlights and police light bars go dark.",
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
                local key = tostring(v)
                if not dimmed[key] then
                    dimmed[key] = {v = v, siren = VEHICLE.IS_VEHICLE_SIREN_ON(v)}
                end
                VEHICLE.SET_VEHICLE_LIGHTS(v, 1)
                VEHICLE.SET_VEHICLE_SIREN(v, false)
                VEHICLE.SET_VEHICLE_INTERIORLIGHT(v, false)
                VEHICLE.SUPPRESS_NEONS_ON_VEHICLE(v, true)
            end
        end
    end,
    stop = function()
        GRAPHICS._DISABLE_FAR_ARTIFICIAL_LIGHTS(false)
        for _, entry in pairs(dimmed) do
            local v = entry.v
            if v:exists() then
                VEHICLE.SET_VEHICLE_LIGHTS(v, 0)
                VEHICLE.SUPPRESS_NEONS_ON_VEHICLE(v, false)
                if entry.siren then VEHICLE.SET_VEHICLE_SIREN(v, true) end
            end
        end
        dimmed = {}
    end,
}
