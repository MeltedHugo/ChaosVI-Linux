-- Your vehicle is rolled half a turn about its own length, keeping its heading and speed (already upside down, it's
-- turned back over). It's lifted 1.2 m first so the roof doesn't land inside the road, less under a ceiling.
-- Rotations in this game are radians (order 2: x pitch, y roll, z yaw); degrees are handled too, just in case.
chaos.effect{
    name = "Flip Vehicle",
    category = "Vehicles",
    metaCategory = "Annoying",
    type = "instant",
    desc = "Your vehicle flips upside down, still going (already upside down, it's turned back over).",
    start = function()
        local v = chaos.vehicle()
        if not v then return end
        local speed = ENTITY.GET_ENTITY_SPEED(v)
        local r = ENTITY.GET_ENTITY_ROTATION(v, 2)
        local degrees = math.abs(r.x) > 6.4 or math.abs(r.y) > 6.4 or math.abs(r.z) > 6.4
        local half = degrees and 180 or math.pi
        local at = chaos.coords(v)
        local lift = 1.2
        local hit, where = chaos.probe(at, chaos.vec(at.x, at.y, at.z + lift + 1.5), v)
        if hit then lift = math.max(0, where.z - at.z - 1.5) end
        ENTITY.SET_ENTITY_COORDS_NO_OFFSET(v, chaos.vec(at.x, at.y, at.z + lift), false, false, false, -1.0)
        local roll = math.abs(r.y) > half * 0.5 and 0 or half
        ENTITY.SET_ENTITY_ROTATION(v, chaos.vec(0, roll, r.z), 2, true)
        PHYSICS.ACTIVATE_PHYSICS(v)
        if speed > 1 then VEHICLE.SET_VEHICLE_FORWARD_SPEED(v, speed, false) end
    end,
}
