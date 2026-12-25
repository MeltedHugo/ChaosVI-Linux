-- Spawns 6 hostile tactical mercenaries armed with heavy launchers in a ring around you.
local models = {"s_m_x_ca_tacticalheavy_00", "s_m_x_ca_tacticallight_00"}
local launchers = {0xFFE8A461, 0x7115D13A, 0xBC1A27DB, 0xC92DC245, 0xBCE93FE3}

chaos.effect{
    name = "Sacrificial Circle",
    category = "Peds",
    metaCategory = "Certainly Deadly",
    type = "instant",
    desc = "Six hostile launcher-wielding mercenaries surround you in a circle.",
    start = function()
        chaos.run(function()
            local me = chaos.player()
            if not me:exists() then return end
            local c = chaos.coords(me)
            for i = 1, 6 do
                local a = (i - 1) * (2.0 * math.pi / 6.0)
                local x, y = c.x + math.cos(a) * 14.0, c.y + math.sin(a) * 14.0
                local gz = chaos.groundZ(chaos.vec(x, y, c.z + 20.0))
                local at = chaos.vec(x, y, (gz or c.z) + 0.4)
                local p = chaos.spawnPed(models[math.random(#models)], at, (math.deg(a) + 90.0) % 360.0)
                if p and p:exists() then
                    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, true)
                    PED.SET_PED_COMBAT_ATTRIBUTES(p, 7, true)
                    PED.SET_PED_COMBAT_ATTRIBUTES(p, 43, true)
                    for _, h in ipairs(launchers) do
                        if chaos.giveWeapon(p, h) then
                            WEAPON.SET_CURRENT_PED_WEAPON(p, h, true, 0, false, false, 0)
                            break
                        end
                    end
                    if me:exists() then
                        PED.REGISTER_TARGET(p, me, true)
                        TASK.TASK_COMBAT_PED(p, me, 0, 0, 0, 0)
                    end
                    chaos.release(p)
                end
            end
        end)
    end,
}
