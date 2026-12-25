-- Every 1.2 s, every vehicle within 70 m (up to 30) that's on the ground, yours too, hops.
local nextHop = 0

chaos.effect{
    name = "Jumpy Traffic",
    category = "Vehicles",
    metaCategory = "Annoying",
    type = "short",
    desc = "Every vehicle around you, yours too, keeps hopping.",
    start = function() nextHop = 0 end,
    tick = function()
        if chaos.now() < nextHop then return end
        nextHop = chaos.now() + 1.2
        local list = chaos.nearbyVehicles(70, 30)
        local mine = chaos.vehicle()
        if mine then list[#list + 1] = mine end
        for _, v in ipairs(list) do
            if v:exists() and (v == mine or not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v)) and not ENTITY.IS_ENTITY_IN_AIR(v) then
                chaos.push(v, 0, 0, 7)
            end
        end
    end,
}
