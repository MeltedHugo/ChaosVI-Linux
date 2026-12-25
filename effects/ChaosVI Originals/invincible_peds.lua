-- Everyone within 70 m (up to 48, not mission people) can't be hurt, newcomers too, checked twice a second.
local tough, nextScan = {}, 0

chaos.effect{
    name = "Invincible Peds",
    category = "Peds",
    metaCategory = "Difficult",
    type = "long",
    desc = "Nobody around you can be hurt.",
    start = function() tough, nextScan = {}, 0 end,
    tick = function()
        if chaos.now() < nextScan then return end
        nextScan = chaos.now() + 0.5
        local me = chaos.player()
        for _, p in ipairs(chaos.nearbyPeds(70, 48)) do
            local key = tostring(p)
            if not tough[key] and p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p) then
                ENTITY.SET_ENTITY_INVINCIBLE(p, true)
                tough[key] = p
            end
        end
    end,
    stop = function()
        for _, p in pairs(tough) do
            if p:exists() then ENTITY.SET_ENTITY_INVINCIBLE(p, false) end
        end
        tough = {}
    end,
}
