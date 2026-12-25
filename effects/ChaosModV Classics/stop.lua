-- Brings you and any vehicle you're in to a complete dead stop.
chaos.effect{
    name = "Stop",
    category = "Player",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Halts all velocity dead in its tracks.",
    start = function()
        local me = chaos.player()
        if not me:exists() then return end
        local v = chaos.vehicle()
        if v and v:exists() then
            VEHICLE.SET_VEHICLE_FORWARD_SPEED(v, 0.0, false)
            ENTITY.SET_ENTITY_VELOCITY(v, chaos.vec(0, 0, 0))
            ENTITY.SET_ENTITY_ANGULAR_VELOCITY(v, chaos.vec(0, 0, 0))
        else
            ENTITY.SET_ENTITY_VELOCITY(me, chaos.vec(0, 0, 0))
        end
    end,
}
