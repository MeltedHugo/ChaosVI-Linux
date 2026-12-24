-- Disables collisions every frame between you (and your car) and nearby traffic, peds, and props.
local cached, nextScan = {}, 0

local function disablePair(a, b)
    if not a or not b or a == b or not a:exists() or not b:exists() then return end
    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(a, b, false)
    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(b, a, false)
end

chaos.effect{
    name = "No Collision",
    category = "Player",
    type = "long",
    desc = "Walk or drive straight through people, vehicles and props without falling through the map.",
    start = function() cached, nextScan = {}, 0 end,
    tick = function()
        local me = chaos.player()
        if not me:exists() then return end
        local mine = chaos.vehicle()
        local now = chaos.now()
        if now >= nextScan then
            nextScan = now + 0.3
            local nextList = {}
            local function addList(src)
                for _, e in ipairs(src) do
                    if e and e ~= me and e ~= mine and e:exists() then
                        nextList[#nextList + 1] = e
                    end
                end
            end
            addList(chaos.nearbyVehicles(45, 36))
            addList(chaos.nearbyPeds(40, 32))
            addList(chaos.objects(30, 28))
            cached = nextList
        end
        for _, e in ipairs(cached) do
            disablePair(me, e)
            if mine and mine:exists() then disablePair(mine, e) end
        end
    end,
    stop = function()
        local me = chaos.player()
        local mine = chaos.vehicle()
        for _, e in ipairs(cached) do
            if e and e:exists() then
                if me:exists() then
                    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(me, e, true)
                    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(e, me, true)
                end
                if mine and mine:exists() then
                    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(mine, e, true)
                    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(e, mine, true)
                end
            end
        end
        cached = {}
    end,
}
