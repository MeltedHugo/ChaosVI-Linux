-- Every NPC driver within 150 m (up to 40 vehicles) is tasked to ram you, and pulled toward you with noticeable force.
-- Every touched vehicle/driver is tracked so stop() releases all of them cleanly.
local touched, nextTask, nextPull = {}, 0, 0

local function driver(v)
    local d = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, -1)
    if d and d:exists() and d ~= chaos.player() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(d) then return d end
end

chaos.effect{
    name = "Traffic Magnet",
    category = "Vehicles",
    metaCategory = "Probably Deadly",
    type = "long",
    desc = "Every driver around you tries to drive into you.",
    start = function() touched, nextTask, nextPull = {}, 0, 0 end,
    tick = function()
        local me = chaos.player()
        local now = chaos.now()
        if now >= nextTask then
            nextTask = now + 1.5
            for _, v in ipairs(chaos.vehiclesWide(150, 40)) do
                local d = driver(v)
                if d then
                    touched[tostring(v)] = v
                    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(d, true)
                    TASK.TASK_VEHICLE_MISSION_PED_TARGET(d, v, me, 2, 55.0, 786468, 0.0, 0.0, true)
                end
            end
        end
        if now < nextPull then return end
        nextPull = now + 0.15
        local c = chaos.coords()
        for key, v in pairs(touched) do
            if not v:exists() then
                touched[key] = nil
            elseif not PED.IS_PED_IN_VEHICLE(me, v, false, false, false) then
                local p = chaos.coords(v)
                local dx, dy = c.x - p.x, c.y - p.y
                local l = math.sqrt(dx * dx + dy * dy)
                if l >= 4 then
                    local strength = l < 45 and 3.2 or 2.0
                    chaos.push(v, dx / l * strength, dy / l * strength, 0)
                end
            end
        end
    end,
    stop = function()
        for _, v in pairs(touched) do
            if v:exists() then
                local d = driver(v)
                if d then
                    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(d, false)
                    TASK.CLEAR_PED_TASKS(d, false, false)
                end
            end
        end
        touched = {}
    end,
}
