-- Any nearby ped that dies splits into two new NPCs (capped at 10 spawned clones for memory safety).
local models = {
    "a_m_x_aa_genpop_casual_mixed_mid_00",
    "a_m_x_aa_tourist_mixed_mixed_mid_00",
    "a_m_x_aa_hiker_casual_mixed_mid_00",
    "a_m_x_aa_streetartist_casual_mixed_mid_00",
}
local active, splitSeen, spawned, busy, nextScan = false, {}, {}, false, 0

chaos.effect{
    name = "Mitosis on Ped Death",
    category = "Peds",
    metaCategory = "Probably Deadly",
    type = "long",
    desc = "Killed NPCs split into two replacements.",
    start = function() active, splitSeen, spawned, busy, nextScan = true, {}, {}, false, 0 end,
    tick = function()
        if not active or busy then return end
        local now = chaos.now()
        if now < nextScan or #spawned >= 10 then return end
        nextScan = now + 0.45
        local me = chaos.player()
        for _, p in ipairs(chaos.nearbyPeds(60, 24)) do
            if p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
                and PED.IS_PED_HUMAN(p) and PED.IS_PED_DEAD_OR_DYING(p, true) then
                local k = tostring(p)
                if not splitSeen[k] then
                    splitSeen[k] = true
                    local at = chaos.coords(p)
                    busy = true
                    chaos.run(function()
                        for j = 1, 2 do
                            if not active or #spawned >= 10 then break end
                            local off = (j == 1) and -0.8 or 0.8
                            local np = chaos.spawnPed(models[math.random(#models)], chaos.vec(at.x + off, at.y + off, at.z + 0.2), math.random() * 360.0)
                            if np and np:exists() then
                                if not active then chaos.remove(np)
                                else spawned[#spawned + 1] = np end
                            end
                        end
                        busy = false
                    end)
                    break
                end
            end
        end
    end,
    stop = function()
        active = false
        for _, np in ipairs(spawned) do
            if np and np:exists() then chaos.release(np) end
        end
        spawned, splitSeen = {}, {}
    end,
}
