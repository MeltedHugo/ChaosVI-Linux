-- Done as Kerosene's Freeze Traffic & Peds: everyone on foot within 200 m (up to 150, not mission people) has their
-- task cleared so they stand, and is frozen; so is every vehicle with someone in it (up to 100), but yours. Held twice
-- a second (the game sometimes lets go). Let go at the end.
local frozen, count, nextScan = {}, 0, 0

local function hold(e)
    local key = tostring(e)
    ENTITY.FREEZE_ENTITY_POSITION(e, true)
    if not frozen[key] then
        frozen[key] = e
        count = count + 1
    end
end

chaos.effect{
    name = "Frozen Peds",
    category = "Peds",
    metaCategory = "Harmless",
    type = "short",
    desc = "Everyone around you is stuck where they stand, drivers and their cars too.",
    start = function() frozen, count, nextScan = {}, 0, 0 end,
    tick = function()
        if chaos.now() < nextScan then return end
        nextScan = chaos.now() + 0.5
        local me = chaos.player()
        for _, p in ipairs(chaos.pedsWide(200, 150)) do
            if p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
                and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) and not PED.IS_PED_DEAD_OR_DYING(p, true) then
                if not frozen[tostring(p)] then TASK.CLEAR_PED_TASKS_IMMEDIATELY(p, false, false) end
                hold(p)
            end
        end
        for _, v in ipairs(chaos.vehiclesWide(200, 100)) do
            if v:exists() and not PED.IS_PED_IN_VEHICLE(me, v, false, false, false) then
                for seat = -1, 2 do
                    local d = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, seat)
                    if d and d:exists() then hold(v); break end
                end
            end
        end
    end,
    stop = function()
        for _, e in pairs(frozen) do
            if e:exists() then ENTITY.FREEZE_ENTITY_POSITION(e, false) end
        end
        chaos.log("Frozen Peds over: " .. count .. " held")
        frozen = {}
    end,
}
