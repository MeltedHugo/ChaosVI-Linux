-- Holding the horn boosts your vehicle forward rapidly.
chaos.effect{
    name = "Honk Boosting",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "short",
    desc = "Honking your horn gives your vehicle a turbo boost.",
    usable = function() return chaos.vehicle() ~= nil end,
    tick = function(dt)
        local v = chaos.vehicle()
        if not v or not v:exists() then return end
        local honking = PAD.IS_CONTROL_PRESSED(0, "INPUT_VEH_HORN") or PAD.GET_CONTROL_UNBOUND_NORMAL(0, "INPUT_VEH_HORN") > 0.5
        if not honking then return end
        local step = math.min(dt or 0.016, 0.05)
        local spd = ENTITY.GET_ENTITY_SPEED(v)
        VEHICLE.SET_VEHICLE_FORWARD_SPEED(v, math.min(72.0, spd + 38.0 * step), false)
    end,
}
