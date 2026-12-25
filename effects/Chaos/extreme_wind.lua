-- Gale-force wind blasts nearby outdoor peds, vehicles and you in shifting gusts; restores wind speed on stop.
local prevWind, nextGust, dir = nil, 0, 0

chaos.effect{
    name = "Extreme Wind",
    category = "Weather",
    metaCategory = "Difficult",
    type = "long",
    desc = "Gale-force winds whip across the city and push everything sideways.",
    start = function()
        prevWind = MISC.GET_WIND_SPEED()
        nextGust, dir = 0, math.random() * 6.283185
        MISC.SET_WIND_SPEED(80.0)
        MISC.SET_WIND_DIRECTION(dir)
    end,
    tick = function()
        local now = chaos.now()
        if now < nextGust then return end
        nextGust = now + 0.25
        dir = (dir + 0.18) % 6.283185
        MISC.SET_WIND_SPEED(80.0)
        MISC.SET_WIND_DIRECTION(dir)

        local gust = 0.75 + math.random() * 0.55
        local wx, wy = math.cos(dir) * gust, math.sin(dir) * gust
        local me = chaos.player()
        for _, p in ipairs(chaos.nearbyPeds(45, 24)) do
            if p ~= me and p:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
                and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false)
                and INTERIOR.GET_INTERIOR_FROM_ENTITY(p) == 0 then
                chaos.push(p, wx * 2.6, wy * 2.6, 0.35)
            end
        end
        local mine = chaos.vehicle()
        for _, v in ipairs(chaos.nearbyVehicles(55, 20)) do
            if v ~= mine and v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v)
                and INTERIOR.GET_INTERIOR_FROM_ENTITY(v) == 0 then
                chaos.push(v, wx * 2.0, wy * 2.0, 0.15)
            end
        end
        if not chaos.inCutscene() then
            local m = chaos.mover()
            if m:exists() and INTERIOR.GET_INTERIOR_FROM_ENTITY(m) == 0 then
                local k = mine and 1.9 or 1.4
                chaos.push(m, wx * k, wy * k, mine and 0.12 or 0.25)
            end
        end
    end,
    stop = function()
        MISC.SET_WIND_SPEED(prevWind or 1.0)
        prevWind = nil
    end,
}
