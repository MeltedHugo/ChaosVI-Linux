-- Multiplies your on-foot running & sprinting animation rate for fast, fully controllable sprinting.
chaos.effect{
    name = "Hyper Sprint",
    category = "Player",
    type = "short",
    desc = "Usain Bolt mode on foot with full sprinting animation and steering.",
    usable = function() return chaos.vehicle() == nil end,
    tick = function()
        local me = chaos.player()
        if not me:exists() then return end
        if chaos.vehicle() or PED.IS_PED_DEAD_OR_DYING(me, true) then
            PED.SET_PED_MOVE_RATE_OVERRIDE(me, 1.0)
            return
        end
        PED.SET_PED_MOVE_RATE_OVERRIDE(me, 2.3)
    end,
    stop = function()
        local me = chaos.player()
        if me:exists() then PED.SET_PED_MOVE_RATE_OVERRIDE(me, 1.0) end
    end,
}
