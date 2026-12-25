-- The game's "Stand Dance ... High" scenarios, played on everyone on foot within 100 m (up to 60) and on you too.
-- Your own dance is cancellable by pressing move, jump, sprint, aim or attack.
local MEN, WOMEN, BOTH = 1, 2, 3
local dances = {
    {0xA9227024, BOTH}, {0x4C47DFD6, BOTH}, {0xCB4A4E11, WOMEN}, {0x8577605B, WOMEN}, {0xC8C29E86, WOMEN}, {0xD6B091A2, WOMEN},
    {0x214E873D, WOMEN}, {0x53C30AFB, WOMEN}, {0x1A2F6C3C, BOTH}, {0x92CC5281, BOTH}, {0xDDE17995, BOTH}, {0x7801796B, BOTH},
    {0xD5B73992, BOTH}, {0x92372543, MEN}, {0x4E6FC46B, MEN}, {0xC3ED327F, BOTH}, {0xE163006E, BOTH}, {0xAF92DD46, BOTH},
    {0xB0472C8E, BOTH}, {0xEB184842, WOMEN}, {0x59CD7CA6, WOMEN},
}
local cancelInputs = {"INPUT_JUMP", "INPUT_SPRINT", "INPUT_AIM", "INPUT_ATTACK", "INPUT_ENTER"}
local dancers, nextScan, selfDancing, selfCancelled, selfStartedAt = {}, 0, false, false, 0

local function pickDance(p)
    local who = PED.IS_PED_MALE(p) and MEN or WOMEN
    for _ = 1, 16 do
        local d = dances[math.random(#dances)]
        if d[2] & who ~= 0 then return d[1] end
    end
end

local function dance(p, hash)
    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, true)
    TASK.TASK_START_SCENARIO_IN_PLACE_HASH(p, hash, -1, true, 0, -1.0, false)
end

local function wantsCancel()
    if math.abs(PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_LR")) > 0.35 then return true end
    if math.abs(PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_UD")) > 0.35 then return true end
    for _, inp in ipairs(cancelInputs) do
        if PAD.IS_CONTROL_PRESSED(0, inp) then return true end
    end
    return false
end

chaos.effect{
    name = "Dance Party",
    category = "Peds",
    metaCategory = "Harmless",
    type = "short",
    desc = "Everyone on foot around you (you included, cancellable by moving) starts dancing.",
    start = function() dancers, nextScan, selfDancing, selfCancelled, selfStartedAt = {}, 0, false, false, chaos.now() end,
    tick = function()
        local me = chaos.player()
        if chaos.inCutscene() then
            if selfDancing and me:exists() then
                TASK.CLEAR_PED_TASKS(me, false, false)
                selfDancing = false
            end
        elseif selfDancing and me:exists() then
            if chaos.now() - selfStartedAt > 0.4 and wantsCancel() then
                TASK.CLEAR_PED_TASKS(me, false, false)
                selfDancing = false
                selfCancelled = true
            end
        elseif not selfCancelled and me:exists() and not PED.IS_PED_DEAD_OR_DYING(me, true)
            and not PED.IS_PED_IN_ANY_VEHICLE(me, false, false, false) and not chaos.knockedOut() then
            local hash = pickDance(me)
            if hash then
                TASK.TASK_START_SCENARIO_IN_PLACE_HASH(me, hash, -1, true, 0, -1.0, false)
                selfDancing = true
                selfStartedAt = chaos.now()
            end
        end

        if chaos.now() < nextScan then return end
        nextScan = chaos.now() + 1.0
        for _, p in ipairs(chaos.pedsWide(100, 60)) do
            local key = tostring(p)
            if not dancers[key] and p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
                and not PED.IS_PED_DEAD_OR_DYING(p, true) and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false)
                and PED.IS_PED_HUMAN(p) then
                local pick = pickDance(p)
                if pick then
                    TASK.CLEAR_PED_TASKS_IMMEDIATELY(p, false, false)
                    PED.SET_PED_KEEP_TASK(p, true)
                    dance(p, pick)
                    dancers[key] = {p = p, hash = pick}
                end
            end
        end
        for _, d in pairs(dancers) do
            local p = d.p
            if p:exists() and not PED.IS_PED_DEAD_OR_DYING(p, true) and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false)
                and not PED.IS_PED_USING_ANY_SCENARIO(p, false) then
                dance(p, d.hash)
            end
        end
    end,
    stop = function()
        local me = chaos.player()
        if selfDancing and me:exists() and not PED.IS_PED_DEAD_OR_DYING(me, true) then
            TASK.CLEAR_PED_TASKS(me, false, false)
        end
        selfDancing = false
        local n, still = 0, 0
        for _, d in pairs(dancers) do
            n = n + 1
            local p = d.p
            if p:exists() and not PED.IS_PED_DEAD_OR_DYING(p, true) then
                if PED.IS_PED_USING_ANY_SCENARIO(p, false) then still = still + 1 end
                PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, false)
                PED.SET_PED_KEEP_TASK(p, false)
                TASK.CLEAR_PED_TASKS(p, false, false)
            end
        end
        chaos.log("Dance Party: " .. n .. " people danced (" .. still .. " still dancing at the end)")
        dancers = {}
    end,
}
