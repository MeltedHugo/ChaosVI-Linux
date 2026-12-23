-- Every NPC driver within 150 m (up to 40 vehicles) is told to ram you (the ram mission), again every 3 s, and every
-- one of those vehicles is pulled your way a little four times a second so they really come. Drivers are let go at
-- the end.
local cars, nextTask, nextPull = {}, 0, 0

local function driver(v)
    local d = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, -1)
    if d and d:exists() and d ~= chaos.player() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(d) then return d end
end

chaos.effect{
    name = "Traffic Magnet",
    category = "Vehicles",
    type = "long",
    desc = "Every driver around you tries to drive into you.",
    start = function() cars, nextTask, nextPull = {}, 0, 0 end,
    tick = function()
        local me = chaos.player()
        local now = chaos.now()
        if now >= nextTask then
            nextTask = now + 3.0
            cars = chaos.vehiclesWide(150, 40)
            for _, v in ipairs(cars) do
                local d = driver(v)
                if d then
                    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(d, true)
                    TASK.TASK_VEHICLE_MISSION_PED_TARGET(d, v, me, 2, 40.0, 786468, 0.0, 0.0, true)
                end
            end
        end
        if now < nextPull then return end
        nextPull = now + 0.25
        local c = chaos.coords()
        for _, v in ipairs(cars) do
            if v:exists() and not PED.IS_PED_IN_VEHICLE(me, v, false, false, false) then
                local p = chaos.coords(v)
                local dx, dy = c.x - p.x, c.y - p.y
                local l = math.sqrt(dx * dx + dy * dy)
                if l >= 3 then chaos.push(v, dx / l * 1.2, dy / l * 1.2, 0) end
            end
        end
    end,
    stop = function()
        for _, v in ipairs(cars) do
            if v:exists() then
                local d = driver(v)
                if d then
                    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(d, false)
                    TASK.CLEAR_PED_TASKS(d, false, false)
                end
            end
        end
        cars = {}
    end,
}
