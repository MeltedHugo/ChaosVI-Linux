-- Spawns a Phantom Custom semi-truck and puts you behind the wheel (stays in the world).
chaos.effect{
    name = "Euro Truck Simulator",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Spawns a Phantom semi-truck and puts you in the driver seat.",
    usable = function() return chaos.canTeleport() end,
    start = function()
        chaos.run(function()
            local me = chaos.player()
            if not me:exists() or not chaos.canTeleport() then return end
            local c = chaos.coords(me)
            local fw = ENTITY.GET_ENTITY_FORWARD_VECTOR(me)
            local pos = chaos.vec(c.x + fw.x * 7.0, c.y + fw.y * 7.0, c.z + 1.0)
            local v = chaos.spawnVehicle("phantom3", pos, ENTITY.GET_ENTITY_HEADING(me))
            if v and v:exists() then
                VEHICLE.SET_VEHICLE_ON_GROUND_PROPERLY(v, true, 0, false)
                if me:exists() and chaos.canTeleport() then PED.SET_PED_INTO_VEHICLE(me, v, -1) end
                chaos.release(v)
            end
        end)
    end,
}
