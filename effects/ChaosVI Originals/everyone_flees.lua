-- Each person within 150 m (up to 120, not mission people) is given the flee-from-you task, new ones every second; the
-- game's own "everyone flee" flag is set every frame too (alone it did nothing). Their tasks are cleared at the end, so
-- they go back to what they were doing.
local fleeing, count, nextScan = {}, 0, 0

chaos.effect{
    name = "Everyone Flees",
    category = "Peds",
    metaCategory = "Annoying",
    type = "short",
    desc = "Everyone runs from you, drivers too.",
    start = function() fleeing, count, nextScan = {}, 0, 0 end,
    tick = function()
        local me = chaos.player()
        PLAYER.SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(me)
        if chaos.now() < nextScan then return end
        nextScan = chaos.now() + 1.0
        for _, p in ipairs(chaos.pedsWide(150, 120)) do
            local key = tostring(p)
            if not fleeing[key] and p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
                and not PED.IS_PED_DEAD_OR_DYING(p, true) then
                TASK.TASK_FLEE_PED(p, me, 0, 0)
                fleeing[key] = p
                count = count + 1
            end
        end
    end,
    stop = function()
        for _, p in pairs(fleeing) do
            if p:exists() and not PED.IS_PED_DEAD_OR_DYING(p, true) then TASK.CLEAR_PED_TASKS(p, false, false) end
        end
        chaos.log("Everyone Flees: " .. count .. " people ran")
        fleeing = {}
    end,
}
