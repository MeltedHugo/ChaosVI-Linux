chaos.effect{
    name = "2x Effect Duration (Meta)",
    category = "Meta",
    metaCategory = "Harmless",
    type = "meta",
    desc = "New effects run for double their time.",
    start = function() chaos.setEffectLength(2) end,
    stop = function() chaos.setEffectLength(1) end,
}
