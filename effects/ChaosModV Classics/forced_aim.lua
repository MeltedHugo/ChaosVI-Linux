-- Forces aiming only when you actually have a gun equipped so unarmed movement isn't broken.
chaos.effect{
    name = "Forced Aim",
    category = "Player",
    metaCategory = "Difficult",
    type = "short",
    desc = "You can't stop aiming while holding a firearm.",
    tick = function()
        local me = chaos.player()
        if not me:exists() or not WEAPON.IS_PED_ARMED(me, 4) then return end
        PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_AIM", 1.0)
        if chaos.vehicle() then PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_AIM", 1.0) end
    end,
}
