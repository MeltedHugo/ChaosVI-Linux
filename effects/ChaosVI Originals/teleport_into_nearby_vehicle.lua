-- The nearest other vehicle within 80 m: the driver's seat if it's free, else a free passenger seat, else the driver
-- is pulled out and you take the wheel.
chaos.effect{
    name = "Teleport Into Nearby Vehicle",
    category = "Player",
    metaCategory = "Annoying",
    type = "instant",
    desc = "You're put in the nearest other vehicle: at the wheel if there's room, the driver thrown out if not. In a "
        .. "vehicle already, you jump to the next one.",
    start = function()
        local mine = chaos.vehicle()
        local v
        for _, c in ipairs(chaos.nearbyVehicles(80, 8)) do
            if c ~= mine and c:exists() and not ENTITY.IS_ENTITY_DEAD(c) and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(c) then v = c; break end
        end
        if not v then chaos.log("Teleport Into Nearby Vehicle: no other vehicle near"); return end
        local seat = -1
        if not VEHICLE.IS_VEHICLE_SEAT_FREE(v, -1) then
            seat = nil
            for k = 0, VEHICLE.GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v) - 1 do
                if VEHICLE.IS_VEHICLE_SEAT_FREE(v, k) then seat = k; break end
            end
            if not seat then  -- full: the driver goes
                local d = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, -1)
                if d and d:exists() then TASK.CLEAR_PED_TASKS_IMMEDIATELY(d, false, false) end
                seat = -1
            end
        end
        PED.SET_PED_INTO_VEHICLE(chaos.player(), v, seat)
    end,
}
