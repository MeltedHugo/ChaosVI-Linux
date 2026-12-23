-- Pulses attack input every 0.12 s with infinite magazine clip; resets infinite clip cleanly on stop.
local nextShot = 0

chaos.effect{
    name = "Trigger Happy",
    category = "Player",
    type = "short",
    desc = "You can't stop firing (with bottomless clips while it lasts).",
    start = function()
        nextShot = 0
        local me = chaos.player()
        if me:exists() then WEAPON.SET_PED_INFINITE_AMMO_CLIP(me, true) end
    end,
    tick = function()
        local me = chaos.player()
        if me:exists() then WEAPON.SET_PED_INFINITE_AMMO_CLIP(me, true) end
        local now = chaos.now()
        if now < nextShot then return end
        nextShot = now + 0.12
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_ATTACK", 1.0)
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_ATTACK", 1.0)
    end,
    stop = function()
        local me = chaos.player()
        if me:exists() then WEAPON.SET_PED_INFINITE_AMMO_CLIP(me, false) end
    end,
}
