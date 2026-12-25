-- Spawns a city bus with an AI driver and puts you into a passenger seat (stays in the world).
local driverModel = "a_m_x_aa_rydemedriver_mixed_mixed_mid_00"

chaos.effect{
    name = "Public Transport",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Spawns a bus with an AI driver and seats you as a passenger.",
    usable = function() return chaos.canTeleport() end,
    start = function()
        chaos.run(function()
            local me = chaos.player()
            if not me:exists() or not chaos.canTeleport() then return end
            local c = chaos.coords(me)
            local fw = ENTITY.GET_ENTITY_FORWARD_VECTOR(me)
            local h = ENTITY.GET_ENTITY_HEADING(me)
            local pos = chaos.vec(c.x + fw.x * 8.0, c.y + fw.y * 8.0, c.z + 1.0)
            local v = chaos.spawnVehicle("bus2", pos, h)
            if not v or not v:exists() then return end
            VEHICLE.SET_VEHICLE_ON_GROUND_PROPERLY(v, true, 0, false)
            local drv = chaos.spawnPed(driverModel, chaos.vec(pos.x + 2.0, pos.y, pos.z), h)
            if drv and drv:exists() then
                PED.SET_PED_INTO_VEHICLE(drv, v, -1)
                TASK.TASK_VEHICLE_DRIVE_WANDER(drv, v, 32.0, 786603, true)
                chaos.release(drv)
            end
            if me:exists() and chaos.canTeleport() then PED.SET_PED_INTO_VEHICLE(me, v, 0) end
            chaos.release(v)
        end)
    end,
}
