-- Knocks everyone nearby and the player into a short ragdoll.
chaos.effect{
    name = "Ragdoll Everyone",
    category = "Peds",
    metaCategory = "Annoying",
    type = "instant",
    desc = "Knocks you and everyone around you flat on the ground.",
    start = function()
        local me = chaos.player()
        if me:exists() and not chaos.vehicle() then chaos.knockOut(2.0) end
        local n = 0
        for _, p in ipairs(chaos.nearbyPeds(60, 32)) do
            if p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
                and not PED.IS_PED_DEAD_OR_DYING(p, true) and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then
                chaos.throw(p, chaos.vec(math.random() * 2.0 - 1.0, math.random() * 2.0 - 1.0, 2.2))
                n = n + 1
                if n >= 24 then break end
            end
        end
    end,
}
