-- Gives your weapons bottomless clips while active.
chaos.effect{
    name = "Unlimited Ammo",
    category = "Player",
    metaCategory = "Harmless",
    type = "long",
    desc = "Shoot endlessly without reloading.",
    start = function()
        local me = chaos.player()
        if me:exists() then WEAPON.SET_PED_INFINITE_AMMO_CLIP(me, true) end
    end,
    tick = function()
        local me = chaos.player()
        if me:exists() then WEAPON.SET_PED_INFINITE_AMMO_CLIP(me, true) end
    end,
    stop = function()
        local me = chaos.player()
        if me:exists() then WEAPON.SET_PED_INFINITE_AMMO_CLIP(me, false) end
    end,
}
