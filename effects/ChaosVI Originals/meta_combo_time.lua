chaos.effect{
    name = "Combo Time (Meta)",
    category = "Meta",
    metaCategory = "Harmless",
    type = "meta",
    desc = "Each time the timer runs out, two more random effects come with the new one.",
    start = function() chaos.setComboEffects(2) end,
    stop = function() chaos.setComboEffects(0) end,
}
