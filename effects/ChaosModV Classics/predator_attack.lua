-- Spawns 2 hostile predators from animals_play.inc; on normal completion they flee or hunt other NPCs and despawn naturally at range.
local models = {"crm_panther_florida_m_00", "crm_panther_black_m_00", "crm_bear_blackamerican_m_00", "crm_bobcat_florida_m_00"}
local spawned, active = {}, false

local function aggro(p, target)
    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, true)
    PED.SET_PED_KEEP_TASK(p, true)
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 7, true)
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 16, true)
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 17, true)
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 43, true)
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 8, false)
    PED.REGISTER_TARGET(p, target, true)
    TASK.TASK_COMBAT_PED(p, target, 0, 0, 0, 0)
end

local function releaseWild(p, me)
    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, false)
    PED.SET_PED_KEEP_TASK(p, false)
    TASK.CLEAR_PED_TASKS(p, false, false)
    local other
    if math.random(0, 1) == 0 then
        for _, cand in ipairs(chaos.nearbyPeds(45, 20)) do
            if cand ~= me and cand ~= p and cand:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(cand) and PED.IS_PED_HUMAN(cand)
                and not PED.IS_PED_DEAD_OR_DYING(cand, true) then
                other = cand
                break
            end
        end
    end
    if other then
        PED.REGISTER_TARGET(p, other, true)
        TASK.TASK_COMBAT_PED(p, other, 0, 0, 0, 0)
    elseif me and me:exists() then
        TASK.TASK_FLEE_PED(p, me, 4, -1)
    end
    chaos.release(p)
end

chaos.effect{
    name = "Predator Attack",
    category = "Peds",
    metaCategory = "Certainly Deadly",
    type = "short",
    desc = "Aggressive panthers and bears hunt you down, then scatter or chase NPCs once over.",
    start = function()
        spawned, active = {}, true
        chaos.run(function()
            local me = chaos.player()
            if not me:exists() then return end
            local c = chaos.coords(me)
            for i = 1, 2 do
                if not active then return end
                local a = math.random() * 2 * math.pi
                local d = 15 + math.random() * 7
                local x, y = c.x + math.cos(a) * d, c.y + math.sin(a) * d
                local gz = chaos.groundZ(chaos.vec(x, y, c.z + 25.0))
                local at = chaos.vec(x, y, (gz or c.z) + 0.5)
                local p = chaos.spawnPed(models[math.random(#models)], at, 0.0)
                if p and p:exists() then
                    if not active then
                        chaos.remove(p)
                        return
                    end
                    spawned[#spawned + 1] = p
                    ENTITY.SET_ENTITY_VISIBLE(p, true)
                    aggro(p, me)
                end
            end
        end)
    end,
    stop = function()
        active = false
        local me = chaos.player()
        local unsafe = not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) or CAM.IS_SCREEN_FADED_OUT()
        for _, p in ipairs(spawned) do
            if p:exists() then
                if unsafe then chaos.remove(p) else releaseWild(p, me) end
            end
        end
        spawned = {}
    end,
}
