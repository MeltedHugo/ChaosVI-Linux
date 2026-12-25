-- Pressing handbrake hops your vehicle into the air.
local wasPressed, nextHop = false, 0

chaos.effect{
    name = "Handbrake Hopping",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "short",
    desc = "Pressing handbrake makes your vehicle hop.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() wasPressed, nextHop = false, 0 end,
    tick = function()
        local v = chaos.vehicle()
        if not v or not v:exists() then wasPressed = false; return end
        local pressed = PAD.IS_CONTROL_PRESSED(0, "INPUT_VEH_HANDBRAKE")
            or PAD.GET_CONTROL_UNBOUND_NORMAL(0, "INPUT_VEH_HANDBRAKE") > 0.5
        local now = chaos.now()
        if pressed and not wasPressed and now >= nextHop and not ENTITY.IS_ENTITY_IN_AIR(v) then
            nextHop = now + 0.45
            chaos.push(v, 0.0, 0.0, 9.5)
        end
        wasPressed = pressed
    end,
}
