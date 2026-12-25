chaos.effect{
    name = "Re-Invoke Recent Effects (Meta)",
    category = "Meta",
    metaCategory = "Harmless",
    type = "instant",
    desc = "The last three effects happen again.",
    start = function() chaos.reinvoke() end,
}
