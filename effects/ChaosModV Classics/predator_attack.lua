-- Spawns 2 hostile predators from animals_play.inc; cleans them up on stop (including death/safety guard).
local models = {"crm_panther_florida_m_00", "crm_panther_black_m_00", "crm_bear_blackamerican_m_00", "crm_bobcat_florida_m_00"}
local spawned, active = {}, false

local function aggro(p, me)
    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, true)
    PED.SET_PED_KEEP_TASK(p, true)
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 7, true)
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 16, true)
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 17, true)
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 43, true)
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 8, false)
    PED.REGISTER_TARGET(p, me, true)
    TASK.TASK_COMBAT_PED(p, me, 0, 0, 0, 0)
end

chaos.effect{
    name = "Predator Attack",
    category = "Peds",
    type = "short",
    desc = "Aggressive panthers and bears hunt you down (removed when over or on death).",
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
        for _, p in ipairs(spawned) do
            if p:exists() then chaos.remove(p) end
        end
        spawned = {}
    end,
}
