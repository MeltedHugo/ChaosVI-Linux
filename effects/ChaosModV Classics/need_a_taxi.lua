-- Spawns 5 burning Minivan Taxis around you that stay visible and solid in the world.
chaos.effect{
    name = "Need a Taxi?",
    category = "Vehicles",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "Spawns burning taxis around you — watch out!",
    start = function()
        chaos.run(function()
            local me = chaos.player()
            if not me:exists() then return end
            local c = chaos.coords(me)
            local made = {}
            for i = 1, 5 do
                local a = (i - 1) * (2.0 * math.pi / 5.0)
                local at = chaos.vec(c.x + math.cos(a) * 8.0, c.y + math.sin(a) * 8.0, c.z + 0.8)
                local v = chaos.spawnVehicle("minivan", at, (math.deg(a) + 90.0) % 360.0, 0x1E3584FF)
                if v and v:exists() then made[#made + 1] = v end
            end
            for _, v in ipairs(made) do
                if v:exists() then
                    ENTITY.SET_ENTITY_VISIBLE(v, true)
                    VEHICLE.SET_VEHICLE_ON_GROUND_PROPERLY(v, true, 0, false)
                    FIRE.START_ENTITY_FIRE(v, 0.0, 0, 0)
                    VEHICLE.SET_VEHICLE_ENGINE_HEALTH(v, 60.0)
                    chaos.release(v)
                end
            end
        end)
    end,
}
