-- After a 4-second countdown, stay above 25 mph (11.2 m/s) while driving or your vehicle explodes.
local armAt, slowSince, boomed = 0, 0, nil

chaos.effect{
    name = "Need for Speed",
    category = "Vehicles",
    type = "short",
    desc = "Stay above 25 mph while driving or your vehicle blows up (4 s grace period).",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function()
        armAt = chaos.now() + 4.0
        slowSince, boomed = 0, nil
        chaos.notify("Need for Speed: stay above 25 mph!")
    end,
    tick = function()
        local v = chaos.vehicle()
        if not v or not v:exists() then
            slowSince = 0
            return
        end
        if v == boomed or ENTITY.IS_ENTITY_DEAD(v) then return end
        local now = chaos.now()
        if now < armAt then return end
        if ENTITY.GET_ENTITY_SPEED(v) < 11.2 then
            if slowSince == 0 then slowSince = now end
            if now - slowSince >= 0.6 then
                boomed = v
                VEHICLE.EXPLODE_VEHICLE(v, true, false, nil)
            end
        else
            slowSince = 0
        end
    end,
    stop = function() slowSince, boomed = 0, nil end,
}
