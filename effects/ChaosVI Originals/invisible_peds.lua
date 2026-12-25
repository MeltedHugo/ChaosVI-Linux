-- Everyone within 70 m (up to 48, not mission people) turns invisible, newcomers too, checked twice a second.
-- Visible again at the end.
local hidden, nextScan = {}, 0

chaos.effect{
    name = "Invisible Peds",
    category = "Peds",
    metaCategory = "Difficult",
    type = "long",
    desc = "Everyone around you turns invisible.",
    start = function() hidden, nextScan = {}, 0 end,
    tick = function()
        if chaos.now() < nextScan then return end
        nextScan = chaos.now() + 0.5
        local me = chaos.player()
        for _, p in ipairs(chaos.nearbyPeds(70, 48)) do
            local key = tostring(p)
            if not hidden[key] and p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p) then
                ENTITY.SET_ENTITY_VISIBLE(p, false)
                hidden[key] = p
            end
        end
    end,
    stop = function()
        for _, p in pairs(hidden) do
            if p:exists() then ENTITY.SET_ENTITY_VISIBLE(p, true) end
        end
        hidden = {}
    end,
}
