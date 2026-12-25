-- Warps nearby non-mission vehicles in a ring right around you.
chaos.effect{
    name = "Teleport All Vehicles to You",
    category = "Vehicles",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "Pulls every nearby vehicle into a pile around you.",
    start = function()
        local me, mine = chaos.player(), chaos.vehicle()
        if not me:exists() then return end
        local c = chaos.coords(me)
        local n = 0
        for _, v in ipairs(chaos.nearbyVehicles(120, 24)) do
            if v:exists() and v ~= mine and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
                n = n + 1
                local a = n * (2.0 * math.pi / 8.0)
                local d = 5.5 + (n // 8) * 3.5
                ENTITY.SET_ENTITY_COORDS_NO_OFFSET(v, chaos.vec(c.x + math.cos(a) * d, c.y + math.sin(a) * d, c.z + 1.2), false, false, false, -1.0)
                if n >= 16 then break end
            end
        end
    end,
}
