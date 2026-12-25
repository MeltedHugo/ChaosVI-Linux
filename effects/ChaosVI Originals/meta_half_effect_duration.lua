chaos.effect{
    name = "0.5x Effect Duration (Meta)",
    category = "Meta",
    metaCategory = "Harmless",
    type = "meta",
    desc = "New effects run for half their time.",
    start = function() chaos.setEffectLength(0.5) end,
    stop = function() chaos.setEffectLength(1) end,
}
