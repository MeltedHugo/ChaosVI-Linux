-- Makes nearby vehicles translucent and disables collisions between them and you / your vehicle; restores cleanly on stop.
local touched, logged = {}, false

local function setNoCollision(target, v, persistentNoCol)
    if not target or not v or not target:exists() or not v:exists() then return end
    -- In RAGE SET_ENTITY_NO_COLLISION_ENTITY(e1, e2, thisFrameOnly): false disables collision persistently until reset.
    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(target, v, not persistentNoCol)
    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(v, target, not persistentNoCol)
end

local function restoreEntry(entry)
    local v, player, veh = entry.v, entry.player, entry.veh
    if v and v:exists() then
        ENTITY.RESET_ENTITY_ALPHA(v)
        setNoCollision(player, v, false)
        setNoCollision(veh, v, false)
    end
end

chaos.effect{
    name = "Ghost Vehicles",
    category = "Vehicles",
    type = "short",
    desc = "Traffic turns translucent and passes straight through you and your car.",
    start = function() touched, logged = {}, false end,
    tick = function()
        local me = chaos.player()
        local mine = chaos.vehicle()
        local list = chaos.vehiclesWide(80, 48)
        if not logged and #list > 0 then
            logged = true
            local sample = list[1]
            local a0 = ENTITY.GET_ENTITY_ALPHA(sample)
            ENTITY.SET_ENTITY_ALPHA(sample, 110, false)
            local a1 = ENTITY.GET_ENTITY_ALPHA(sample)
            chaos.log(string.format("Ghost Vehicles: %d vehicles, alpha %d -> %d", #list, a0, a1))
        end
        for _, v in ipairs(list) do
            if v ~= mine and v:exists() then
                local k = tostring(v)
                local e = touched[k]
                if not e then
                    e = {v = v, player = me, veh = mine}
                    touched[k] = e
                else
                    if e.veh and e.veh ~= mine then setNoCollision(e.veh, v, false) end
                    e.player, e.veh = me, mine
                end
                ENTITY.SET_ENTITY_ALPHA(v, 110, false)
                setNoCollision(me, v, true)
                if mine and mine:exists() then setNoCollision(mine, v, true) end
            end
        end
    end,
    stop = function()
        for _, entry in pairs(touched) do restoreEntry(entry) end
        touched = {}
    end,
}
