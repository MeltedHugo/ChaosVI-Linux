-- Turns you or your vehicle 180 degrees around while keeping the same speed.
chaos.effect{
    name = "Wrong Way",
    category = "Player",
    metaCategory = "Difficult",
    type = "instant",
    desc = "Spins you 180 degrees around without slowing down.",
    start = function()
        local me = chaos.player()
        if not me:exists() then return end
        local v = chaos.vehicle()
        if v and v:exists() then
            local spd = ENTITY.GET_ENTITY_SPEED(v)
            local r = ENTITY.GET_ENTITY_ROTATION(v, 2)
            ENTITY.SET_ENTITY_ROTATION(v, chaos.vec(r.x, r.y, (r.z + 180.0) % 360.0), 2, true)
            VEHICLE.SET_VEHICLE_FORWARD_SPEED(v, spd, false)
        else
            local h = ENTITY.GET_ENTITY_HEADING(me)
            ENTITY.SET_ENTITY_HEADING(me, (h + 180.0) % 360.0)
        end
    end,
}
