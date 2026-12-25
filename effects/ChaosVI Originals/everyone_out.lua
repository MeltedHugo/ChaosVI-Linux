-- Everyone in the vehicles within 80 m (up to 30) gets out.
chaos.effect{
    name = "Everyone Out",
    category = "Peds",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Everyone in the vehicles around you gets out.",
    start = function()
        local me = chaos.player()
        for _, v in ipairs(chaos.nearbyVehicles(80, 30)) do
            if v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
                for seat = -1, 7 do
                    local p = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, seat)
                    if p and p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p) and PED.IS_PED_HUMAN(p) then
                        TASK.TASK_LEAVE_ANY_VEHICLE(p, 0, 0)
                    end
                end
            end
        end
    end,
}
