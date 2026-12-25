-- Makes you (and your current vehicle) semi-transparent; cleanly resets alpha on vehicle exit or stop.
local lastVeh = nil

local function resetAlpha(e)
    if e and e:exists() then ENTITY.RESET_ENTITY_ALPHA(e) end
end

chaos.effect{
    name = "Ghostly",
    category = "Player",
    metaCategory = "Harmless",
    type = "long",
    desc = "You and your vehicle turn half see-through like a ghost.",
    start = function() lastVeh = nil end,
    tick = function()
        local me = chaos.player()
        if me:exists() then ENTITY.SET_ENTITY_ALPHA(me, 95, false) end
        local v = chaos.vehicle()
        if lastVeh and lastVeh ~= v then resetAlpha(lastVeh) end
        lastVeh = v
        if v and v:exists() then ENTITY.SET_ENTITY_ALPHA(v, 95, false) end
    end,
    stop = function()
        resetAlpha(chaos.player())
        resetAlpha(lastVeh)
        resetAlpha(chaos.vehicle())
        lastVeh = nil
    end,
}
