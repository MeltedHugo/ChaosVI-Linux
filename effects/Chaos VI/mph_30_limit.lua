-- Every vehicle within 100 m (up to 48), yours too, is held to 30 mph (13.41 m/s); checked 4 times a second. At the
-- end each gets a limit no vehicle reaches.
local limited, nextScan = {}, 0

chaos.effect{
    name = "30 MPH Limit",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "long",
    desc = "No vehicle around you, yours included, goes faster than 30 mph.",
    start = function() limited, nextScan = {}, 0 end,
    tick = function()
        if chaos.now() < nextScan then return end
        nextScan = chaos.now() + 0.25
        local list = chaos.nearbyVehicles(100, 48)
        local mine = chaos.vehicle()
        if mine then list[#list + 1] = mine end
        for _, v in ipairs(list) do
            if v:exists() and (v == mine or not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v)) then
                ENTITY.SET_ENTITY_MAX_SPEED(v, 13.41)
                limited[tostring(v)] = v
            end
        end
    end,
    stop = function()
        for _, v in pairs(limited) do
            if v:exists() then ENTITY.SET_ENTITY_MAX_SPEED(v, 1000.0) end
        end
        limited = {}
    end,
}
