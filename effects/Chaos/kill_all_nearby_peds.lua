-- Silently kills nearby non-mission pedestrians without explosions.
chaos.effect{
    name = "Kill All Nearby Peds",
    category = "Peds",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Everyone nearby drops dead silently.",
    start = function()
        local me = chaos.player()
        local n = 0
        for _, p in ipairs(chaos.pedsWide(100, 60)) do
            if p:exists() and p ~= me and not PED.IS_PED_A_PLAYER(p) and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
                and not PED.IS_PED_DEAD_OR_DYING(p, true) then
                ENTITY.SET_ENTITY_HEALTH(p, 0, nil, false, false)
                n = n + 1
                if n >= 40 then break end
            end
        end
    end,
}
