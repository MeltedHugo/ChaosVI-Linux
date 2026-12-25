-- The 12 nearest people within 45 m blow up (not you, nor anyone in your vehicle).
chaos.effect{
    name = "Obliterate Nearby Peds",
    category = "Peds",
    metaCategory = "Certainly Deadly",
    type = "instant",
    desc = "The people nearest you blow up.",
    start = function()
        local me, mine = chaos.player(), chaos.vehicle()
        local n = 0
        for _, p in ipairs(chaos.nearbyPeds(45, 24)) do
            if p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p) and not (mine and PED.IS_PED_IN_VEHICLE(p, mine, false, false, false)) then
                FIRE.ADD_EXPLOSION(chaos.coords(p), 0, 1.0, true, false, 0.4)
                n = n + 1
                if n >= 12 then break end
            end
        end
    end,
}
