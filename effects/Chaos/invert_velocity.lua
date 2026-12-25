-- Reverses your current horizontal velocity vector instantly.
chaos.effect{
    name = "Invert Current Velocity",
    category = "Player",
    metaCategory = "Difficult",
    type = "instant",
    desc = "Flips your velocity in the exact opposite direction.",
    start = function()
        local me = chaos.player()
        if not me:exists() then return end
        local v = chaos.vehicle()
        if v and v:exists() then
            local fw = ENTITY.GET_ENTITY_FORWARD_VECTOR(v)
            local spd = math.max(8.0, ENTITY.GET_ENTITY_SPEED(v))
            ENTITY.SET_ENTITY_VELOCITY(v, chaos.vec(-fw.x * spd, -fw.y * spd, 1.5))
        else
            local fw = ENTITY.GET_ENTITY_FORWARD_VECTOR(me)
            local spd = math.max(8.0, ENTITY.GET_ENTITY_SPEED(me) * 1.4)
            chaos.throw(me, chaos.vec(-fw.x * spd, -fw.y * spd, 4.0))
        end
    end,
}
