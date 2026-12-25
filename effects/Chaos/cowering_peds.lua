-- Nearby non-mission pedestrians (including newly spawned ones) drop and cower in terror.
local tracked, nextRefresh, nextScan = {}, {}, 0

local function releaseAll()
    for _, p in pairs(tracked) do
        if p and p:exists() and not PED.IS_PED_DEAD_OR_DYING(p, true) then
            PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, false)
            TASK.CLEAR_PED_TASKS(p, false, false)
        end
    end
    tracked, nextRefresh = {}, {}
end

local function makeCower(me, now)
    for k, p in pairs(tracked) do
        if not p or not p:exists() or PED.IS_PED_DEAD_OR_DYING(p, true) then
            tracked[k] = nil
            nextRefresh[k] = nil
        end
    end

    for _, p in ipairs(chaos.allPeds(150.0, 160)) do
        if p ~= me and p:exists() and PED.IS_PED_HUMAN(p)
            and not PED.IS_PED_A_PLAYER(p)
            and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
            and not PED.IS_PED_DEAD_OR_DYING(p, true) then
            if PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then
                local v = PED.GET_VEHICLE_PED_IS_USING(p, false)
                if v and v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v)
                    and ENTITY.GET_ENTITY_SPEED(v) < 10.0 then
                    TASK.TASK_LEAVE_VEHICLE(p, v, 0, 0, 0)
                end
            else
                local k = tostring(p)
                local cowering = PED._IS_PED_COWERING(p) ~= 0
                if not tracked[k] or not cowering or now >= (nextRefresh[k] or 0) then
                    tracked[k] = p
                    nextRefresh[k] = now + 8.0
                    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, true)
                    if not cowering then
                        TASK.CLEAR_PED_TASKS(p, false, false)
                    end
                    TASK.TASK_COWER(p, 15000, me, 0)
                end
            end
        end
    end
end

chaos.effect{
    name = "Cowering Peds",
    category = "Peds",
    metaCategory = "Harmless",
    type = "short",
    desc = "Every nearby pedestrian drops down and cowers in terror.",
    start = function()
        tracked, nextRefresh, nextScan = {}, {}, 0
        local me = chaos.player()
        if not chaos.inCutscene() and me:exists() then makeCower(me, chaos.now()) end
    end,
    tick = function()
        local now = chaos.now()
        if now < nextScan then return end
        nextScan = now + 0.4
        if chaos.inCutscene() then return end
        local me = chaos.player()
        if me:exists() then makeCower(me, now) end
    end,
    stop = releaseAll,
}
