-- Up to 60 people within 120 m catch fire: the drivers of the vehicles around you first (the people list may leave
-- them out), then everyone else.
chaos.effect{
    name = "Ignite Peds",
    category = "Peds",
    metaCategory = "Difficult",
    type = "instant",
    desc = "People around you catch fire, drivers too.",
    start = function()
        local me = chaos.player()
        local list, seen = {}, {}
        local function add(p)
            local key = tostring(p)
            if p and p:exists() and p ~= me and not seen[key] then
                seen[key] = true
                list[#list + 1] = p
            end
        end
        for _, v in ipairs(chaos.vehiclesWide(120, 50)) do
            local d = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, -1)
            if d and d:exists() and not PED.IS_PED_A_PLAYER(d) then add(d) end
        end
        for _, p in ipairs(chaos.pedsWide(120, 80)) do add(p) end
        local n = 0
        for _, p in ipairs(list) do
            if not PED.IS_PED_DEAD_OR_DYING(p, true) then
                FIRE.START_ENTITY_FIRE(p, 0.0, 0, 0)
                n = n + 1
                if n >= 60 then break end
            end
        end
        chaos.log("Ignite Peds: " .. n .. " set alight")
    end,
}
