-- Any vehicle within 100 m (up to 40), yours too, that crashes blows up. A crash: its speed falls by more than 2.5 m/s
-- in a tick at over 50 m/s2 (about 5 g; hard braking is about 1 g), or its body loses more than 25 health at speed.
-- Each vehicle is read every tick against its last reading. The list of vehicles is refreshed twice a second (v0.14.8:
-- it was asked for every frame); the speeds are still read every frame.
local last, list, nextScan = {}, {}, 0

chaos.effect{
    name = "Vehicles Explode on Impact",
    category = "Vehicles",
    metaCategory = "Certainly Deadly",
    type = "short",
    desc = "Any vehicle near you that crashes blows up, yours too.",
    start = function() last, list, nextScan = {}, {}, 0 end,
    tick = function()
        if chaos.now() >= nextScan then
            nextScan = chaos.now() + 0.5
            list = chaos.nearbyVehicles(100, 40)
            local mine = chaos.vehicle()
            if mine then list[#list + 1] = mine end
        end
        local now = chaos.now()
        local next = {}
        for _, v in ipairs(list) do
            if v:exists() and not ENTITY.IS_ENTITY_DEAD(v) and (v == chaos.vehicle() or not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v)) then
                local key = tostring(v)
                local speed, body = ENTITY.GET_ENTITY_SPEED(v), VEHICLE.GET_VEHICLE_BODY_HEALTH(v)
                local prev = last[key]
                local crash = false
                if prev then
                    local dt = math.max(0.001, now - prev.t)
                    local drop = prev.speed - speed
                    crash = (drop > 2.5 and drop / dt > 50 and prev.speed > 5) or (prev.body - body > 25 and prev.speed > 4)
                end
                if crash then
                    VEHICLE.EXPLODE_VEHICLE(v, true, false, nil)
                else
                    next[key] = {speed = speed, body = body, t = now}
                end
            end
        end
        last = next
    end,
    stop = function() last, list = {}, {} end,
}
