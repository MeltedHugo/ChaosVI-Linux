-- Teleports nearby non-mission NPCs into a circle right around you.
chaos.effect{
    name = "Teleport All Peds To You",
    category = "Peds",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "Teleports nearby pedestrians right around you.",
    start = function()
        local me = chaos.player()
        if not me:exists() then return end
        local c = chaos.coords(me)
        local n = 0
        for _, p in ipairs(chaos.pedsWide(120, 32)) do
            if p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
                and not PED.IS_PED_DEAD_OR_DYING(p, true) and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then
                n = n + 1
                local a = (n - 1) * (2.0 * math.pi / 10.0)
                local d = 3.0 + (n // 10) * 1.8
                ENTITY.SET_ENTITY_COORDS_NO_OFFSET(p, chaos.vec(c.x + math.cos(a) * d, c.y + math.sin(a) * d, c.z + 0.5), false, false, false, -1.0)
                if n >= 20 then break end
            end
        end
    end,
}
