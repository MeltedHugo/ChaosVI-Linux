-- Safely disables collisions between you (and your vehicle) and nearby vehicles, peds, and props (including trunk cargo).
local touched, nextScan = {}, 0

local function setPair(a, b, restore)
    if not a or not b or a == b or not a:exists() or not b:exists() then return end
    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(a, b, restore)
    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(b, a, restore)
end

local function touchList(me, mine, list, activeKeys)
    for _, e in ipairs(list) do
        if e and e ~= me and e ~= mine and e:exists() then
            local k = tostring(e)
            activeKeys[k] = true
            local rec = touched[k]
            local isVehObj = ENTITY.IS_ENTITY_AN_OBJECT(e) and ENTITY.IS_ENTITY_ATTACHED_TO_ANY_VEHICLE(e)
            if not rec or rec.mine ~= mine then
                if rec and rec.mine and rec.mine ~= mine then setPair(rec.mine, e, true) end
                touched[k] = {e = e, me = me, mine = mine, vehObj = (rec and rec.vehObj) or isVehObj}
                setPair(me, e, false)
                if mine and mine:exists() then setPair(mine, e, false) end
            end
            if isVehObj and not touched[k].vehObj then
                touched[k].vehObj = true
            end
            -- Objects carried/attached inside traffic vehicle trunks pass cleanly when collider is disabled while attached.
            if touched[k].vehObj and ENTITY.IS_ENTITY_ATTACHED_TO_ANY_VEHICLE(e) then
                ENTITY.SET_ENTITY_COLLISION(e, false, false, false)
            end
        end
    end
end

local function restoreRecord(rec, curMe, curMine)
    if not rec.e or not rec.e:exists() then return end
    if rec.vehObj then ENTITY.SET_ENTITY_COLLISION(rec.e, true, true, false) end
    if curMe and curMe:exists() then setPair(curMe, rec.e, true) end
    if rec.me and rec.me:exists() and rec.me ~= curMe then setPair(rec.me, rec.e, true) end
    if curMine and curMine:exists() then setPair(curMine, rec.e, true) end
    if rec.mine and rec.mine:exists() and rec.mine ~= curMine then setPair(rec.mine, rec.e, true) end
end

chaos.effect{
    name = "No Collision",
    category = "Player",
    metaCategory = "Harmless",
    type = "long",
    desc = "Walk or drive straight through traffic, parked cars, people, and props.",
    start = function() touched, nextScan = {}, 0 end,
    tick = function()
        local me = chaos.player()
        if not me:exists() then return end
        local mine = chaos.vehicle()
        local now = chaos.now()
        if now < nextScan then return end
        nextScan = now + 0.14
        local activeKeys = {}
        touchList(me, mine, chaos.vehiclesWide(50, 48), activeKeys)
        touchList(me, mine, chaos.nearbyPeds(45, 32), activeKeys)
        touchList(me, mine, chaos.objects(45, 80), activeKeys)
        for k, rec in pairs(touched) do
            if not activeKeys[k] or not rec.e:exists() then
                restoreRecord(rec, me, mine)
                touched[k] = nil
            end
        end
    end,
    stop = function()
        local me = chaos.player()
        local mine = chaos.vehicle()
        for _, rec in pairs(touched) do
            restoreRecord(rec, me, mine)
        end
        touched = {}
    end,
}
