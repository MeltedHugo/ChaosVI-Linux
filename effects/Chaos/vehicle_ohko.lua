-- Your current vehicle explodes at the slightest scratch or collision impact.
local tracked, prevBody, prevEng, prevSpd = nil, nil, nil, 0

chaos.effect{
    name = "Vehicle OHKO",
    category = "Vehicles",
    metaCategory = "Certainly Deadly",
    type = "long",
    desc = "Your vehicle explodes on the slightest bump or damage.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() tracked, prevBody, prevEng, prevSpd = nil, nil, nil, 0 end,
    tick = function()
        local v = chaos.vehicle()
        if not v or not v:exists() or ENTITY.IS_ENTITY_DEAD(v) then
            tracked, prevBody, prevEng, prevSpd = nil, nil, nil, 0
            return
        end
        local body = VEHICLE.GET_VEHICLE_BODY_HEALTH(v)
        local eng = VEHICLE.GET_VEHICLE_ENGINE_HEALTH(v)
        local spd = ENTITY.GET_ENTITY_SPEED(v)
        if v ~= tracked then
            tracked, prevBody, prevEng, prevSpd = v, body, eng, spd
            return
        end
        local hit = (prevBody and body < prevBody - 0.5)
            or (prevEng and eng < prevEng - 1.0)
            or (prevSpd > 4.0 and (prevSpd - spd) > 2.2)
        if hit then
            VEHICLE.EXPLODE_VEHICLE(v, true, false, nil)
            tracked, prevBody, prevEng, prevSpd = nil, nil, nil, 0
            return
        end
        prevBody, prevEng, prevSpd = body, eng, spd
    end,
    stop = function() tracked, prevBody, prevEng, prevSpd = nil, nil, nil, 0 end,
}
