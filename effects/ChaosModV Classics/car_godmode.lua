-- Makes your current vehicle invincible until exit or effect end.
local lastVeh = nil

local function restoreVeh(v)
    if v and v:exists() then
        ENTITY.SET_ENTITY_INVINCIBLE(v, false)
        VEHICLE.SET_VEHICLE_STRONG(v, false)
    end
end

chaos.effect{
    name = "Car Godmode",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "long",
    desc = "Your vehicle becomes indestructible.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() lastVeh = nil end,
    tick = function()
        local v = chaos.vehicle()
        if lastVeh and lastVeh ~= v then restoreVeh(lastVeh) end
        lastVeh = v
        if v and v:exists() then
            ENTITY.SET_ENTITY_INVINCIBLE(v, true)
            VEHICLE.SET_VEHICLE_STRONG(v, true)
        end
    end,
    stop = function()
        restoreVeh(lastVeh)
        restoreVeh(chaos.vehicle())
        lastVeh = nil
    end,
}
