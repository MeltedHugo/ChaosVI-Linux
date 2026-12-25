-- Every vehicle within 150 m (up to 80) blows up, except yours and any within 6 m of you.
chaos.effect{
    name = "Exploding Traffic",
    category = "Vehicles",
    metaCategory = "Certainly Deadly",
    type = "instant",
    desc = "Every vehicle around you blows up.",
    start = function()
        local me = chaos.player()
        local c = chaos.coords()
        local n = 0
        for _, v in ipairs(chaos.vehiclesWide(150, 80)) do
            local p = chaos.coords(v)
            local d = math.sqrt((p.x - c.x) ^ 2 + (p.y - c.y) ^ 2 + (p.z - c.z) ^ 2)
            if d >= 6 and not ENTITY.IS_ENTITY_DEAD(v) and not PED.IS_PED_IN_VEHICLE(me, v, false, false, false) then
                VEHICLE.EXPLODE_VEHICLE(v, true, false, nil)
                n = n + 1
            end
        end
        chaos.log("Exploding Traffic: " .. n .. " vehicles")
    end,
}
