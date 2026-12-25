-- Every 1.4 s, non-mission NPC drivers nearby perform a random sudden swerve, brake or burst of speed.
local nextJolt = 0
local actions = {7, 8, 9, 10, 11}  -- swerve left/right, accelerate, brake-turn left/right

chaos.effect{
    name = "Erratic Drivers",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "NPC drivers around you suddenly swerve, floor it or slam the brakes.",
    start = function() nextJolt = 0 end,
    tick = function()
        local now = chaos.now()
        if now < nextJolt then return end
        nextJolt = now + 1.4
        local me = chaos.player()
        for _, v in ipairs(chaos.nearbyVehicles(90, 24)) do
            if v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
                local d = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, -1)
                if d and d:exists() and d ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(d) then
                    local act = actions[math.random(#actions)]
                    TASK.TASK_VEHICLE_TEMP_ACTION(d, v, act, 850)
                end
            end
        end
    end,
}
