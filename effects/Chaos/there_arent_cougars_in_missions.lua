-- Spawns a hostile normal Florida panther right behind you that attacks immediately.
local models = {"crm_panther_florida_m_00", "crm_panther_florida_f_00"}

chaos.effect{
    name = "There Aren't Cougars in Missions",
    category = "Peds",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "Spawns a hostile Florida panther right behind you that attacks immediately.",
    usable = function() return not chaos.inCutscene() end,
    start = function()
        chaos.run(function()
            local me = chaos.player()
            if chaos.inCutscene() or not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) or CAM.IS_SCREEN_FADED_OUT() then
                return
            end
            local v = chaos.vehicle()
            local ref = (v and v:exists()) and v or me
            local c = chaos.coords(ref)
            local fw = ENTITY.GET_ENTITY_FORWARD_VECTOR(ref)
            local d = (ref == v) and 4.5 or 3.5
            local bx, by = c.x - fw.x * d, c.y - fw.y * d
            local gz = chaos.groundZ(chaos.vec(bx, by, c.z + 8.0))
            local bz = (gz and math.abs(gz - c.z) <= 6.0) and (gz + 0.3) or (c.z + 0.3)
            local h = (math.deg(math.atan(-(c.x - bx), c.y - by)) + 360.0) % 360.0

            local model = models[math.random(#models)]
            local p = chaos.spawnPed(model, chaos.vec(bx, by, bz), h)
            if p and p:exists() then
                ENTITY.SET_ENTITY_VISIBLE(p, true)
                ENTITY.SET_ENTITY_INVINCIBLE(p, false)
                ENTITY.SET_ENTITY_CAN_BE_DAMAGED(p, true)
                PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, true)
                PED.SET_PED_KEEP_TASK(p, true)
                for _, id in ipairs({7, 16, 17, 43}) do
                    PED.SET_PED_COMBAT_ATTRIBUTES(p, id, true)
                end
                PED.SET_PED_COMBAT_ATTRIBUTES(p, 8, false)
                if me:exists() then
                    PED.REGISTER_TARGET(p, me, true)
                    TASK.TASK_COMBAT_PED(p, me, 0, 0, 0, 0)
                end
                chaos.release(p)
                chaos.log("There Aren't Cougars in Missions: spawned " .. model .. " behind player")
            end
        end)
    end,
}
