-- Nearby non-mission pedestrians eagerly follow you everywhere without attacking.
local tracked, nextScan = {}, 0

local function releaseAll()
    for _, entry in pairs(tracked) do
        local p = entry.ped
        if p and p:exists() and not PED.IS_PED_DEAD_OR_DYING(p, true) then
            PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, false)
            PED.SET_PED_KEEP_TASK(p, false)
            TASK.CLEAR_PED_TASKS(p, false, false)
        end
    end
    tracked = {}
end

local function makeFollow(me)
    local count = 0
    for _, p in ipairs(chaos.pedsWide(75.0, 32)) do
        if p ~= me and p:exists() and PED.IS_PED_HUMAN(p)
            and not PED.IS_PED_A_PLAYER(p)
            and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
            and not PED.IS_PED_DEAD_OR_DYING(p, true) then
            local k = tostring(p)
            local entry = tracked[k]
            if not entry then
                if PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then
                    local v = PED.GET_VEHICLE_PED_IS_USING(p, false)
                    if v and v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) and ENTITY.GET_ENTITY_SPEED(v) < 7.0 then
                        TASK.TASK_LEAVE_VEHICLE(p, v, 0, 0, 0)
                    end
                else
                    count = count + 1
                    local ang = (count * 2.39996) % (2.0 * math.pi)
                    local off = chaos.vec(math.cos(ang) * 2.0, math.sin(ang) * 2.0 - 1.2, 0.0)
                    entry = {ped = p, off = off}
                    tracked[k] = entry
                    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, true)
                    PED.SET_PED_KEEP_TASK(p, true)
                    TASK.TASK_FOLLOW_TO_OFFSET_OF_ENTITY(p, me, off, 2.6, -1, 1.8, true, true, false, false, false)
                end
            elseif not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then
                TASK.TASK_FOLLOW_TO_OFFSET_OF_ENTITY(p, me, entry.off, 2.6, -1, 1.8, true, true, false, false, false)
            end
        end
    end
end

chaos.effect{
    name = "Follow Player",
    category = "Peds",
    metaCategory = "Annoying",
    type = "short",
    desc = "Everyone nearby crowds behind you and follows you everywhere.",
    start = function()
        tracked, nextScan = {}, 0
        local me = chaos.player()
        if not chaos.inCutscene() and me:exists() then makeFollow(me) end
    end,
    tick = function()
        local now = chaos.now()
        if now < nextScan then return end
        nextScan = now + 0.85
        if chaos.inCutscene() then return end
        local me = chaos.player()
        if me:exists() then makeFollow(me) end
    end,
    stop = releaseAll,
}
