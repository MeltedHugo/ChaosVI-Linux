-- Attaches you onto the roof of the nearest traffic car (exits your car first and syncs roof offset reliably).
local attachedCar, meSaved, active = nil, nil, false

local function detachNow()
    active = false
    local me = chaos.player()
    local t = (me and me:exists()) and me or meSaved
    if t and t:exists() and ENTITY.IS_ENTITY_ATTACHED(t) then
        ENTITY.DETACH_ENTITY(t, true, true)
    end
    if t and t:exists() and attachedCar and attachedCar:exists() then
        ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(t, attachedCar, true)
        ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(attachedCar, t, true)
    end
    attachedCar, meSaved = nil, nil
end

chaos.effect{
    name = "Attach to Nearest Car",
    category = "Vehicles",
    metaCategory = "Annoying",
    type = "short",
    desc = "Sticks you onto the roof of the nearest traffic car.",
    usable = function() return chaos.canTeleport() end,
    start = function()
        detachNow()
        active = true
        chaos.run(function()
            local me, mine = chaos.player(), chaos.vehicle()
            if not me:exists() then return end
            local best
            for _, v in ipairs(chaos.nearbyVehicles(90, 30)) do
                if v:exists() and v ~= mine and not ENTITY.IS_ENTITY_DEAD(v) and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
                    best = v
                    break
                end
            end
            if not best then chaos.notify("Attach to Nearest Car: no traffic nearby"); active = false; return end
            if mine then
                TASK.TASK_LEAVE_ANY_VEHICLE(me, 0, 0)
                for _ = 1, 90 do
                    if not active or not chaos.vehicle() then break end
                    chaos.wait(16)
                end
            end
            if not active or not me:exists() or not best:exists() then return end
            if chaos.vehicle() then TASK.CLEAR_PED_TASKS_IMMEDIATELY(me, false, false) end
            meSaved, attachedCar = me, best
            ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(me, best, false)
            ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(best, me, false)
            local pos = chaos.coords(best)
            ENTITY.SET_ENTITY_COORDS_NO_OFFSET(me, chaos.vec(pos.x, pos.y, pos.z + 1.35), false, false, false, -1.0)
            ENTITY.ATTACH_ENTITY_TO_ENTITY(me, best, 0, chaos.vec(0.0, 0.0, 1.35), chaos.vec(0.0, 0.0, 0.0), false, false, false, true, 2)
        end)
    end,
    tick = function()
        if not active or not attachedCar then return end
        local me = chaos.player()
        if not me:exists() or not attachedCar:exists() or ENTITY.IS_ENTITY_DEAD(attachedCar) or PED.IS_PED_DEAD_OR_DYING(me, true) then
            detachNow()
            return
        end
        ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(me, attachedCar, false)
        ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(attachedCar, me, false)
        if not ENTITY.IS_ENTITY_ATTACHED_TO_ENTITY(me, attachedCar) then
            ENTITY.ATTACH_ENTITY_TO_ENTITY(me, attachedCar, 0, chaos.vec(0.0, 0.0, 1.35), chaos.vec(0.0, 0.0, 0.0), false, false, false, true, 2)
            if not ENTITY.IS_ENTITY_ATTACHED_TO_ENTITY(me, attachedCar) then
                local pos = chaos.coords(attachedCar)
                ENTITY.SET_ENTITY_COORDS_NO_OFFSET(me, chaos.vec(pos.x, pos.y, pos.z + 1.35), false, false, false, -1.0)
            end
        end
    end,
    stop = detachNow,
}
