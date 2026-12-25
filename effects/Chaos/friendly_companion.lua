-- Spawns a loyal dog companion that follows and defends you, then wanders naturally when done.
local companions = {"crm_dog_rottweiler_m_00", "crm_dog_shepherdgerman_m_00"}
local pet, active, nextTick, curTarget = nil, false, 0, nil

local function dist(a, b)
    return math.sqrt((a.x - b.x)^2 + (a.y - b.y)^2 + (a.z - b.z)^2)
end

local function findThreat(me)
    local mc = chaos.coords(me)
    local best, bestD = nil, 45.0
    for _, cand in ipairs(chaos.pedsWide(45.0, 24)) do
        if cand ~= me and cand ~= pet and cand:exists()
            and not PED.IS_PED_A_PLAYER(cand)
            and not PED.IS_PED_DEAD_OR_DYING(cand, true)
            and (PED.IS_PED_IN_COMBAT(cand, me) or PED.GET_RELATIONSHIP_BETWEEN_PEDS(cand, me) >= 4) then
            local d = dist(chaos.coords(cand), mc)
            if d < bestD then
                best, bestD = cand, d
            end
        end
    end
    return best
end

chaos.effect{
    name = "Friendly Companion",
    category = "Peds",
    metaCategory = "Harmless",
    type = "long",
    desc = "Spawns a loyal dog companion that follows and defends you.",
    start = function()
        pet, active, nextTick, curTarget = nil, true, 0, nil
        chaos.run(function()
            local me = chaos.player()
            if chaos.inCutscene() or not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) or CAM.IS_SCREEN_FADED_OUT() then
                return
            end
            local c = chaos.coords(me)
            local fw = ENTITY.GET_ENTITY_FORWARD_VECTOR(me)
            local x, y = c.x + fw.x * 2.5 + 1.0, c.y + fw.y * 2.5
            local gz = chaos.groundZ(chaos.vec(x, y, c.z + 8.0))
            local at = chaos.vec(x, y, (gz or c.z) + 0.3)
            local model = companions[math.random(#companions)]
            local p = chaos.spawnPed(model, at, ENTITY.GET_ENTITY_HEADING(me))
            if not p or not p:exists() then return end
            if not active then
                chaos.remove(p)
                return
            end
            pet = p
            ENTITY.SET_ENTITY_VISIBLE(p, true)
            ENTITY.SET_ENTITY_INVINCIBLE(p, false)
            ENTITY.SET_ENTITY_CAN_BE_DAMAGED(p, true)
            local myGrp = PED.GET_PED_RELATIONSHIP_GROUP_HASH(me)
            PED.SET_PED_RELATIONSHIP_GROUP_HASH(p, myGrp)
            PED.SET_PED_KEEP_TASK(p, true)
            PED.SET_PED_COMBAT_ATTRIBUTES(p, 7, true)
            PED.SET_PED_COMBAT_ATTRIBUTES(p, 16, true)
            PED.SET_PED_COMBAT_ATTRIBUTES(p, 17, true)
            PED.SET_PED_COMBAT_ATTRIBUTES(p, 43, true)
            PED.SET_PED_COMBAT_ATTRIBUTES(p, 8, false)
            TASK.TASK_FOLLOW_TO_OFFSET_OF_ENTITY(p, me, chaos.vec(1.4, -1.2, 0.0), 2.8, -1, 1.8, true, true, false, false, false)
            chaos.log("Friendly Companion: spawned " .. model)
        end)
    end,
    tick = function()
        if not active or not pet then return end
        local now = chaos.now()
        if now < nextTick then return end
        nextTick = now + 0.7
        if not pet:exists() or PED.IS_PED_DEAD_OR_DYING(pet, true) then
            pet = nil
            return
        end
        if chaos.inCutscene() then return end
        local me = chaos.player()
        if not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) then return end

        local myGrp = PED.GET_PED_RELATIONSHIP_GROUP_HASH(me)
        if PED.GET_PED_RELATIONSHIP_GROUP_HASH(pet) ~= myGrp then
            PED.SET_PED_RELATIONSHIP_GROUP_HASH(pet, myGrp)
        end

        local threat = findThreat(me)
        if threat then
            if curTarget ~= threat then
                curTarget = threat
                PED.REGISTER_TARGET(pet, threat, true)
                TASK.TASK_COMBAT_PED(pet, threat, 0, 0, 0, 0)
            end
        else
            curTarget = nil
            local d = dist(chaos.coords(pet), chaos.coords(me))
            if d > 55.0 and not PED.IS_PED_IN_ANY_VEHICLE(me, false, false, false) then
                local mc = chaos.coords(me)
                local fw = ENTITY.GET_ENTITY_FORWARD_VECTOR(me)
                local rx, ry = mc.x - fw.x * 3.0, mc.y - fw.y * 3.0
                local gz = chaos.groundZ(chaos.vec(rx, ry, mc.z + 8.0))
                if gz then ENTITY.SET_ENTITY_COORDS_NO_OFFSET(pet, chaos.vec(rx, ry, gz + 0.3), false, false, false, -1.0) end
            end
            TASK.TASK_FOLLOW_TO_OFFSET_OF_ENTITY(pet, me, chaos.vec(1.4, -1.2, 0.0), 2.8, -1, 1.8, true, true, false, false, false)
        end
    end,
    stop = function()
        active = false
        if pet and pet:exists() then
            local me = chaos.player()
            if not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) or CAM.IS_SCREEN_FADED_OUT() then
                chaos.remove(pet)
            else
                PED.SET_PED_KEEP_TASK(pet, false)
                chaos.release(pet)
            end
        end
        pet, curTarget = nil, nil
    end,
}
