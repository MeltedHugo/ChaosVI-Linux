-- After a 4-second countdown, stay above 25 mph (11.2 m/s) while driving or your vehicle explodes.
local MIN_MPS, MIN_MPH, GRACE_SECS, FAIL_SECS = 11.2, 25, 4.0, 0.6
local armAt, slowSince, boomed = 0, 0, nil

chaos.effect{
    name = "Need for Speed",
    category = "Vehicles",
    metaCategory = "Certainly Deadly",
    type = "short",
    desc = "Stay above 25 mph while driving or your vehicle blows up (4 s grace period).",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function()
        armAt = chaos.now() + GRACE_SECS
        slowSince, boomed = 0, nil
    end,
    tick = function()
        local v = chaos.vehicle()
        if not v or not v:exists() then
            slowSince = 0
            return
        end
        if v == boomed or ENTITY.IS_ENTITY_DEAD(v) then return end

        local now = chaos.now()
        local speed = ENTITY.GET_ENTITY_SPEED(v)
        local mph = math.floor(speed * 2.23694 + 0.5)
        local armed = now >= armAt

        if armed then
            if speed < MIN_MPS then
                if slowSince == 0 then slowSince = now end
                if now - slowSince >= FAIL_SECS then
                    boomed = v
                    VEHICLE.EXPLODE_VEHICLE(v, true, false, nil)
                    return
                end
            else
                slowSince = 0
            end
        else
            slowSince = 0
        end

        local status, col
        if not armed then
            status = string.format("ARMING IN %.1fs", math.max(0.0, armAt - now))
            col = 0xFFC04DFF
        elseif slowSince > 0 then
            local left = math.max(0.0, FAIL_SECS - (now - slowSince))
            status = string.format("SPEED UP! BOOM IN %.1fs", left)
            col = (math.floor(now * 8) % 2 == 0) and 0xFF3030FF or 0xFFFFFFFF
        else
            status = string.format("KEEP SPEED >= %d MPH", MIN_MPH)
            col = 0x4DFF88FF
        end

        chaos.drawRect(0.5 - 0.145, 0.055, 0.29, 0.088, 0x000000C8)
        chaos.drawText("NEED FOR SPEED", 0.5, 0.060, 0.024, 0xFF4FA3FF, 1)
        chaos.drawText(string.format("%d / %d mph", mph, MIN_MPH), 0.5, 0.088, 0.028, col, 1)
        chaos.drawText(status, 0.5, 0.118, 0.020, col, 1)
    end,
    stop = function() slowSince, boomed = 0, nil end,
}
