-- Disables vehicle-to-vehicle/player collision per frame via SET_ENTITY_NO_COLLISION_ENTITY (true = this frame only).
chaos.effect{
    name = "Ghost Vehicles",
    category = "Vehicles",
    type = "short",
    desc = "Vehicles pass straight through you and your car like ghosts.",
    tick = function()
        local me = chaos.mover()
        if not me:exists() then return end
        for _, v in ipairs(chaos.nearbyVehicles(60, 24)) do
            if v ~= me and v:exists() then ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(me, v, true) end
        end
    end,
}
