chaos.effect{
    name = "What's Happening? (Meta)",
    category = "Meta",
    metaCategory = "Annoying",
    type = "meta",
    desc = "The timer bar and the effect list are replaced by just \"What's Happening?\".",
    start = function() chaos.hideUi(true) end,
    stop = function() chaos.hideUi(false) end,
}
