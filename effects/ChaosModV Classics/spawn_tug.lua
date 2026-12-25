-- Spawns a Marquis sailboat on water or an Airtug utility tug on land; stays in the world.
chaos.effect{
    name = "Spawn Tug",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Spawns a tugboat on water or an Airtug on land.",
    start = function()
        chaos.run(function()
            local me = chaos.player()
            if not me:exists() then return end
            local c = chaos.coords(me)
            local fw = ENTITY.GET_ENTITY_FORWARD_VECTOR(me)
            local model = (ENTITY.IS_ENTITY_IN_WATER(me) or PED.IS_PED_SWIMMING(me)) and "marquis" or "airtug"
            local pos = chaos.vec(c.x + fw.x * 7.5, c.y + fw.y * 7.5, c.z + 1.0)
            local v = chaos.spawnVehicle(model, pos, ENTITY.GET_ENTITY_HEADING(me))
            if v and v:exists() then
                if model == "airtug" then VEHICLE.SET_VEHICLE_ON_GROUND_PROPERLY(v, true, 0, false) end
                chaos.release(v)
            end
        end)
    end,
}
