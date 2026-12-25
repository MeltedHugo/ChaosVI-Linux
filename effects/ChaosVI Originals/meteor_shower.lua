-- An explosion every 0.6 s, 12-55 m from you in a random direction.
local nextAt = 0

chaos.effect{
    name = "Meteor Shower",
    category = "World",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "Explosions rain down around you (not too close).",
    start = function() nextAt = 0 end,
    tick = function()
        local now = chaos.now()
        if now < nextAt then return end
        nextAt = now + 0.6
        local c = chaos.coords()
        local a, d = math.random() * 2 * math.pi, 12 + math.random() * 43
        FIRE.ADD_EXPLOSION(chaos.vec(c.x + math.cos(a) * d, c.y + math.sin(a) * d, c.z), 0, 1.0, true, false, 0.4)
    end,
}
