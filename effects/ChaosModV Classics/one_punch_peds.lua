-- Multiplies NPC melee damage dramatically; resets to default cleanly on stop.
chaos.effect{
    name = "One-Punch Peds",
    category = "Peds",
    type = "short",
    desc = "NPC melee punches hit like a truck.",
    start = function() PED.SET_AI_MELEE_WEAPON_DAMAGE_MODIFIER(100.0) end,
    tick = function() PED.SET_AI_MELEE_WEAPON_DAMAGE_MODIFIER(100.0) end,
    stop = function() PED.RESET_AI_MELEE_WEAPON_DAMAGE_MODIFIER() end,
}
