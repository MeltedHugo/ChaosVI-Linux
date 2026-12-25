-- Makes nearby NPCs abandon their vehicles and wander away on foot.
chaos.effect{
    name = "Walk Off",
    category = "Peds",
    metaCategory = "Annoying",
    type = "instant",
    desc = "Everyone nearby exits their cars and walks off.",
    start = function()
        local me = chaos.player()
        for _, p in ipairs(chaos.pedsWide(90, 50)) do
            if p:exists() and p ~= me and not PED.IS_PED_A_PLAYER(p) and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
                and PED.IS_PED_HUMAN(p) and not PED.IS_PED_DEAD_OR_DYING(p, true) then
                if PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then
                    TASK.TASK_LEAVE_ANY_VEHICLE(p, 0, 0)
                else
                    TASK.TASK_WANDER_STANDARD(p, 10.0, 10)
                end
            end
        end
    end,
}
