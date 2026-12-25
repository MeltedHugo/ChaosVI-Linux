-- Makes nearby traffic vehicles invisible while keeping drivers visible; restores visibility on stop.
local nextScan, hidden = 0, {}

chaos.effect{
    name = "Invisible Traffic",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "long",
    desc = "Other vehicles around you turn invisible.",
    start = function() nextScan, hidden = 0, {} end,
    tick = function()
        local now = chaos.now()
        if now < nextScan then return end
        nextScan = now + 0.4
        local mine = chaos.vehicle()
        for _, v in ipairs(chaos.nearbyVehicles(80, 32)) do
            if v ~= mine and v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
                ENTITY.SET_ENTITY_VISIBLE(v, false)
                hidden[tostring(v)] = v
            end
        end
    end,
    stop = function()
        for _, v in pairs(hidden) do
            if v:exists() then ENTITY.SET_ENTITY_VISIBLE(v, true) end
        end
        hidden = {}
    end,
}
