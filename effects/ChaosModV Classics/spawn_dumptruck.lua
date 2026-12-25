-- Spawns a massive Dump truck in front of you that stays in the world.
chaos.effect{
    name = "Spawn Dumptruck",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Drops a giant Dump truck right in front of you.",
    start = function()
        chaos.run(function()
            local me = chaos.player()
            if not me:exists() then return end
            local c = chaos.coords(me)
            local fw = ENTITY.GET_ENTITY_FORWARD_VECTOR(me)
            local pos = chaos.vec(c.x + fw.x * 10.0, c.y + fw.y * 10.0, c.z + 1.2)
            local v = chaos.spawnVehicle("dump", pos, ENTITY.GET_ENTITY_HEADING(me))
            if v and v:exists() then
                VEHICLE.SET_VEHICLE_ON_GROUND_PROPERLY(v, true, 0, false)
                chaos.release(v)
            end
        end)
    end,
}
