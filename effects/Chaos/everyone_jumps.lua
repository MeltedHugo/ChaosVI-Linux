-- Every 1.4 s, nearby on-foot peds jump into the air.
local nextJump = 0

chaos.effect{
    name = "Everyone Jumps",
    category = "Peds",
    metaCategory = "Harmless",
    type = "short",
    desc = "Everyone on foot around you keeps jumping.",
    start = function() nextJump = 0 end,
    tick = function()
        local now = chaos.now()
        if now < nextJump then return end
        nextJump = now + 1.4
        local me = chaos.player()
        for _, p in ipairs(chaos.nearbyPeds(70, 30)) do
            if p ~= me and p:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
                and not PED.IS_PED_DEAD_OR_DYING(p, true) and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then
                TASK.TASK_JUMP(p, false)
            end
        end
    end,
}
