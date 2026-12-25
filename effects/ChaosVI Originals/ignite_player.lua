-- Lit again whenever it goes out (not while swimming), and your health isn't let below a quarter while it burns, so it
-- lasts the whole time.
local nextCheck = 0

local function alive()
    local me = chaos.player()
    return me:exists() and not PED.IS_PED_DEAD_OR_DYING(me, true)
end

chaos.effect{
    name = "Ignite Player",
    category = "Player",
    metaCategory = "Certainly Deadly",
    type = "short",
    desc = "You're on fire, and it keeps burning.",
    start = function()
        nextCheck = 0
        FIRE.START_ENTITY_FIRE(chaos.player(), 0.0, 0, 0)
    end,
    tick = function()
        if chaos.inCutscene() then
            local me = chaos.player()
            if me:exists() and FIRE.IS_ENTITY_ON_FIRE(me) then FIRE.STOP_ENTITY_FIRE(me, false, false) end
            return
        end
        if chaos.now() < nextCheck then return end
        nextCheck = chaos.now() + 0.4
        if not alive() then return end
        local me = chaos.player()
        if not FIRE.IS_ENTITY_ON_FIRE(me) and not PED.IS_PED_SWIMMING(me) then FIRE.START_ENTITY_FIRE(me, 0.0, 0, 0) end
        local floor = math.max(1, ENTITY.GET_ENTITY_MAX_HEALTH(me, false) // 4)
        if ENTITY.GET_ENTITY_HEALTH(me) < floor then ENTITY.SET_ENTITY_HEALTH(me, floor, nil, false, false) end
    end,
    stop = function()
        local me = chaos.player()
        if me:exists() then FIRE.STOP_ENTITY_FIRE(me, false, false) end
    end,
}
