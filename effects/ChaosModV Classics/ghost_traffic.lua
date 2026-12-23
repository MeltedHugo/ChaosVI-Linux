-- Makes nearby vehicles translucent and disables collisions between them and you / your vehicle; restores cleanly on stop.
local touched = {}

local function setGhost(target, v, enable)
    if not target or not v or not target:exists() or not v:exists() then return end
    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(target, v, enable)
    ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(v, target, enable)
end

local function restoreEntry(entry)
    local v, player, veh = entry.v, entry.player, entry.veh
    if v and v:exists() then
        ENTITY.RESET_ENTITY_ALPHA(v)
        setGhost(player, v, false)
        setGhost(veh, v, false)
    end
end

chaos.effect{
    name = "Ghost Vehicles",
    category = "Vehicles",
    type = "short",
    desc = "Traffic turns translucent and passes straight through you and your car.",
    start = function() touched = {} end,
    tick = function()
        local me = chaos.player()
        local mine = chaos.vehicle()
        for _, v in ipairs(chaos.vehiclesWide(80, 48)) do
            if v ~= mine and v:exists() then
                local k = tostring(v)
                local e = touched[k]
                if not e then
                    e = {v = v, player = me, veh = mine}
                    touched[k] = e
                else
                    if e.veh and e.veh ~= mine then setGhost(e.veh, v, false) end
                    e.player, e.veh = me, mine
                end
                ENTITY.SET_ENTITY_ALPHA(v, 110, false)
                setGhost(me, v, true)
                if mine and mine:exists() then setGhost(mine, v, true) end
            end
        end
    end,
    stop = function()
        for _, entry in pairs(touched) do restoreEntry(entry) end
        touched = {}
    end,
}
