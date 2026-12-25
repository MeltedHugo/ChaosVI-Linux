-- Nearby non-mission pedestrians stop in place and continuously turn to stare at you.
local tracked, nextScan = {}, 0

local function releaseAll()
    for _, p in pairs(tracked) do
        if p and p:exists() and not PED.IS_PED_DEAD_OR_DYING(p, true) then
            PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, false)
            TASK.CLEAR_PED_TASKS(p, false, false)
        end
    end
    tracked = {}
end

local function stareAt(me)
    for _, p in ipairs(chaos.pedsWide(60.0, 32)) do
        if p ~= me and p:exists() and PED.IS_PED_HUMAN(p)
            and not PED.IS_PED_A_PLAYER(p)
            and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
            and not PED.IS_PED_DEAD_OR_DYING(p, true)
            and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then
            local k = tostring(p)
            if not tracked[k] then
                tracked[k] = p
                PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, true)
                TASK.CLEAR_PED_TASKS(p, false, false)
            end
            TASK.TASK_TURN_PED_TO_FACE_ENTITY(p, me, 2500, 0.0, 0.0, 0.0)
        end
    end
end

chaos.effect{
    name = "Stop and Stare",
    category = "Peds",
    metaCategory = "Annoying",
    type = "short",
    desc = "Everyone nearby stops dead in their tracks and stares right at you.",
    start = function()
        tracked, nextScan = {}, 0
        local me = chaos.player()
        if not chaos.inCutscene() and me:exists() then stareAt(me) end
    end,
    tick = function()
        local now = chaos.now()
        if now < nextScan then return end
        nextScan = now + 0.55
        if chaos.inCutscene() then return end
        local me = chaos.player()
        if me:exists() then stareAt(me) end
    end,
    stop = releaseAll,
}
