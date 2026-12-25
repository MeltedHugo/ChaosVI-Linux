-- Spawns 10 hostile wild boars around you using the verified crm_boar_wild_m_00 model.
chaos.effect{
    name = "Here Piggy Piggy Piggy",
    category = "Peds",
    metaCategory = "Certainly Deadly",
    type = "instant",
    desc = "Spawns 10 hostile wild boars around you.",
    start = function()
        chaos.run(function()
            local me = chaos.player()
            if not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) or CAM.IS_SCREEN_FADED_OUT() then return end
            local c = chaos.coords(me)
            local made = 0
            for i = 1, 10 do
                if not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) or CAM.IS_SCREEN_FADED_OUT() then return end
                local a = (i - 1) * (2.0 * math.pi / 10.0) + (math.random() - 0.5) * 0.25
                local d = 12.0 + math.random() * 6.0
                local x, y = c.x + math.cos(a) * d, c.y + math.sin(a) * d
                local gz = chaos.groundZ(chaos.vec(x, y, c.z + 25.0))
                local at = chaos.vec(x, y, (gz or c.z) + 0.5)
                local h = (math.deg(math.atan(-(c.x - x), c.y - y)) + 360.0) % 360.0
                local p = chaos.spawnPed("crm_boar_wild_m_00", at, h)
                if p and p:exists() then
                    made = made + 1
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
                end
            end
            chaos.log(string.format("Here Piggy Piggy Piggy: spawned %d/10 boars", made))
        end)
    end,
}
