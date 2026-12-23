-- Shared by Everyone Hates You and Peds Riot. People are turned
-- as Kerosene's Zombie Mode does: they ignore what goes on around them, fight hard and never flee.
ChaosVI = ChaosVI or {}

local ALWAYS_FIGHT, ALWAYS_FLEE, OVERWHELMED, CHARGE, CHASE_ON_FOOT = 7, 8, 15, 16, 17
local FISTS_VS_ARMED, NO_FLEE, FLEE_VEH_DAMAGED, FLEE_IN_VEHICLE, LEAVE_VEHICLES = 23, 43, 64, 65, 75
ChaosVI.LEAVE_VEHICLES = LEAVE_VEHICLES

function ChaosVI.fightHard(p)
    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, true)
    PED.SET_PED_KEEP_TASK(p, true)
    PED.SET_PED_COMBAT_ABILITY(p, 2)  -- professional
    for _, id in ipairs({ALWAYS_FIGHT, FISTS_VS_ARMED, NO_FLEE, CHARGE, CHASE_ON_FOOT, LEAVE_VEHICLES}) do
        PED.SET_PED_COMBAT_ATTRIBUTES(p, id, true)
    end
    for _, id in ipairs({ALWAYS_FLEE, OVERWHELMED, FLEE_VEH_DAMAGED, FLEE_IN_VEHICLE}) do
        PED.SET_PED_COMBAT_ATTRIBUTES(p, id, false)
    end
end

local function dist(a, b) return math.sqrt((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2 + (a.z - b.z) ^ 2) end

-- Peds Riot's weapons: every valid weapon of the pistol, revolver, SMG, rifle, shotgun, sniper and heavy groups from
-- the game's list, plus the Deever Tech GLR40, the Hillinger Boomer and the Hauners H-AT (always in: the game's weapon
-- check doesn't take every real weapon). Built once.
local pool
local function riotPool()
    if pool then return pool end
    pool = {}
    local groups = {}
    for _, g in ipairs({"GROUP_PISTOL", "GROUP_REVOLVER", "GROUP_SMG", "GROUP_RIFLE", "GROUP_SHOTGUN", "GROUP_SNIPER", "GROUP_HEAVY"}) do
        groups[chaos.joaat(g)] = true
    end
    local seen = {}
    for _, w in ipairs(chaos.weapons()) do
        if WEAPON.IS_WEAPON_VALID(w.hash) and groups[WEAPON.GET_WEAPONTYPE_GROUP(w.hash)] then
            pool[#pool + 1] = w.hash
            seen[w.hash] = true
        end
    end
    for _, extra in ipairs({0x7115D13A, 0x9A605B86, 0x1FEF3CBD}) do
        if not seen[extra] then pool[#pool + 1] = extra end
    end
    chaos.log("Peds Riot weapons: " .. #pool)
    return pool
end

-- The state of a crowd effect. all: true for Everyone Hates You (the 32 nearest within 50 m, fists, all at you), false
-- for Peds Riot (up to 40 within 120 m, each armed first, then fighting the nearest other one, or you).
local c

function ChaosVI.crowdStart(all)
    c = {all = all, turned = {}, byKey = {}, queue = {}, armed = {}, armBusy = false, nextTick = 0, ticks = 0,
         nextArmCheck = 0, gen = (c and c.gen or 0) + 1}
end

-- A worker for the riot: up to 6 people from the queue get a weapon each, one at a time (a weapon given mid-fight was
-- the likeliest cause of a crash, so they fight only once armed).
local function armSome()
    if c.armBusy or #c.queue == 0 then return end
    c.armBusy = true
    local gen = c.gen
    chaos.run(function()
        local weapons = riotPool()
        local given, tried = 0, 0
        while c.gen == gen and #c.queue > 0 and tried < 6 do
            local p = table.remove(c.queue, 1)
            local key = tostring(p)
            if p:exists() and not PED.IS_PED_DEAD_OR_DYING(p, true) and not c.armed[key] then
                tried = tried + 1
                if #weapons > 0 and chaos.giveWeapon(p, weapons[math.random(#weapons)]) then
                    given = given + 1
                    c.armed[key] = true
                end
                chaos.wait(0)
            end
        end
        if c.gen == gen then
            c.armBusy = false
            if given > 0 then chaos.log("Peds Riot: " .. given .. " of " .. tried .. " armed") end
        end
    end)
end

local function queued(p)
    for _, q in ipairs(c.queue) do if q == p then return true end end
    return false
end

function ChaosVI.crowdTick()
    if not c or chaos.now() < c.nextTick then return end
    c.nextTick = chaos.now() + 1.0
    c.ticks = c.ticks + 1
    for i = #c.turned, 1, -1 do
        local t = c.turned[i]
        if not t.p:exists() then
            c.byKey[t.key] = nil
            table.remove(c.turned, i)
        end
    end
    local me = chaos.player()
    local all = c.all
    local cap = all and 32 or 40
    -- new people: every second for Everyone Hates You, every 3 s for the riot (a wider search that spreads the fight)
    if all or c.ticks % 3 == 1 then
        local found = all and chaos.nearbyPeds(50, cap) or chaos.pedsWide(120, cap * 2)
        for _, p in ipairs(found) do
            local key = tostring(p)
            if #c.turned < cap and not c.byKey[key] and p:exists() and p ~= me and not PED.IS_PED_DEAD_OR_DYING(p, true)
                and PED.IS_PED_HUMAN(p) then
                if all then  -- fists
                    local fists = WEAPON._GET_DEFAULT_UNARMED_WEAPON_HASH(p)
                    if fists and fists ~= 0 then WEAPON.SET_CURRENT_PED_WEAPON(p, fists, true, 0, false, false, 0) end
                    ChaosVI.fightHard(p)
                else  -- a weapon first, then the fight
                    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, true)
                    c.queue[#c.queue + 1] = p
                    PED.SET_PED_ACCURACY(p, 25 + math.random(0, 39))
                end
                local t = {p = p, key = key, fighter = all, armTries = all and 0 or 1, retarget = 0}
                c.turned[#c.turned + 1] = t
                c.byKey[key] = t
            end
        end
    end
    -- where each one is and whether it's still up, read once
    for _, t in ipairs(c.turned) do
        t.up = not PED.IS_PED_DEAD_OR_DYING(t.p, true)
        if t.up then t.at = chaos.coords(t.p) end
    end
    local mine = chaos.coords()
    if c.ticks % 5 == 0 then  -- how big the fight is, every 5 s (for the timings in ViceHook.log)
        local up, fighting, armed = 0, 0, 0
        for _, t in ipairs(c.turned) do
            if t.up then up = up + 1 end
            if t.fighter and t.up then fighting = fighting + 1 end
            if c.armed[t.key] then armed = armed + 1 end
        end
        chaos.log((all and "Everyone Hates You" or "Peds Riot") .. ": " .. #c.turned .. " people, " .. up .. " up, " .. fighting .. " fighting, " .. armed .. " armed")
    end
    if not all then
        -- every 3 s, anyone not armed yet goes back in the queue (3 tries in all); anyone armed is never queued again
        if chaos.now() >= c.nextArmCheck and not c.armBusy and #c.queue == 0 then
            c.nextArmCheck = chaos.now() + 3.0
            for _, t in ipairs(c.turned) do
                if t.up and t.armTries < 3 then
                    if c.armed[t.key] then t.armTries = 99
                    else t.armTries = t.armTries + 1; c.queue[#c.queue + 1] = t.p end
                end
            end
        end
        armSome()
        for _, t in ipairs(c.turned) do
            if not t.fighter and t.up and (c.armed[t.key] or (t.armTries >= 3 and not queued(t.p))) then
                ChaosVI.fightHard(t.p)
                t.fighter = true
            end
        end
    end
    -- each fighter keeps its target 6-10 s (or until that one is down), and is only told again when it isn't fighting it
    for i, t in ipairs(c.turned) do
        if t.fighter and t.up and (all or (i + c.ticks) % 2 == 0) then
            local tg = t.target
            if tg and chaos.now() < t.retarget and tg:exists() and not PED.IS_PED_DEAD_OR_DYING(tg, true) then
                if not PED.IS_PED_IN_COMBAT(t.p, tg) and math.random(3) == 1 then TASK.TASK_COMBAT_PED(t.p, tg, 0, 0, 0, 0) end
            else
                local target
                if all then
                    target = me
                else
                    local best = 1e9
                    for j, o in ipairs(c.turned) do
                        if j ~= i and o.up then
                            local d = dist(t.at, o.at)
                            if d < best then best, target = d, o.p end
                        end
                    end
                    local toMe = dist(t.at, mine)
                    if not target and toMe < 30 then target = me end
                    if toMe < 60 and math.random(3) == 1 then target = me end  -- one in three goes for you when you're near
                end
                t.target = target
                t.retarget = chaos.now() + 6 + math.random() * 4
                if target and not PED.IS_PED_IN_COMBAT(t.p, target) then
                    PED.REGISTER_TARGET(t.p, target, true)
                    TASK.TASK_COMBAT_PED(t.p, target, 0, 0, 0, 0)
                end
            end
        end
    end
end

function ChaosVI.crowdStop()
    if not c then return end
    for _, t in ipairs(c.turned) do
        if t.p:exists() and not PED.IS_PED_DEAD_OR_DYING(t.p, true) then
            PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(t.p, false)
            TASK.CLEAR_PED_TASKS(t.p, false, false)
        end
    end
    c.gen = c.gen + 1  -- a weapon worker still going stops
    c.turned, c.byKey, c.queue, c.armed = {}, {}, {}, {}
    c.armBusy = false
end
