-- Arms a nearby vehicle with a 6-second bomb (or detonates as soon as you get in).
chaos.effect{
    name = "Give Random Car a Bomb",
    category = "Vehicles",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "Rigs a nearby car with a hidden bomb.",
    start = function()
        local mine = chaos.vehicle()
        local target
        for _, v in ipairs(chaos.nearbyVehicles(75, 24)) do
            if v:exists() and v ~= mine and not ENTITY.IS_ENTITY_DEAD(v) and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
                target = v
                break
            end
        end
        if not target then chaos.notify("Give Random Car a Bomb: no car nearby"); return end
        chaos.notify("One nearby car has been rigged!")
        chaos.run(function()
            local deadline = chaos.now() + 6.0
            while target:exists() and not ENTITY.IS_ENTITY_DEAD(target) do
                if chaos.vehicle() == target or chaos.now() >= deadline then
                    VEHICLE.EXPLODE_VEHICLE(target, true, false, nil)
                    break
                end
                chaos.wait(100)
            end
        end)
    end,
}
