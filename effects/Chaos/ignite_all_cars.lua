-- Sets all nearby vehicles on fire.
chaos.effect{
    name = "Ignite All Cars",
    category = "Vehicles",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "Every vehicle around you catches fire.",
    start = function()
        local n = 0
        for _, v in ipairs(chaos.vehiclesWide(110, 40)) do
            if v:exists() and not ENTITY.IS_ENTITY_DEAD(v) and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
                FIRE.START_ENTITY_FIRE(v, 0.0, 0, 0)
                n = n + 1
                if n >= 30 then break end
            end
        end
    end,
}
