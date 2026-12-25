-- Disables collisions between the player's vehicle and all nearby vehicles, peds, and props (not ground).
local touched, nextScan = {}, 0

local function addNoCol(v, list)
    for _, e in ipairs(list) do
        if e and e ~= v and e:exists() then
            local k = tostring(e) .. "@" .. tostring(v)
            if not touched[k] then touched[k] = {a = v, b = e} end
            ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(v, e, false)
            ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(e, v, false)
        end
    end
end

chaos.effect{
    name = "Non-Solid Car",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "short",
    desc = "Your vehicle passes straight through traffic, peds, and props.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() touched, nextScan = {}, 0 end,
    tick = function()
        local v = chaos.vehicle()
        if not v or not v:exists() then return end
        local now = chaos.now()
        if now < nextScan then return end
        nextScan = now + 0.35
        addNoCol(v, chaos.nearbyVehicles(50, 32))
        addNoCol(v, chaos.nearbyPeds(40, 24))
        addNoCol(v, chaos.objects(30, 24))
    end,
    stop = function()
        for _, p in pairs(touched) do
            if p.a and p.a:exists() and p.b and p.b:exists() then
                ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(p.a, p.b, true)
                ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(p.b, p.a, true)
            end
        end
        touched = {}
    end,
}
