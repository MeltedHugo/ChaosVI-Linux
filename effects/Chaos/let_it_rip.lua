-- Spins the player's own vehicle wildly like a Beyblade.
chaos.effect{
    name = "LET IT RIP",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "Your own vehicle spins rapidly out of control.",
    usable = function() return chaos.vehicle() ~= nil end,
    tick = function()
        if chaos.inCutscene() then return end
        local v = chaos.vehicle()
        if v and v:exists() then ENTITY.SET_ENTITY_ANGULAR_VELOCITY(v, chaos.vec(0.0, 0.0, 12.0)) end
    end,
}
