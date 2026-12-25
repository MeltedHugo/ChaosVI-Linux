chaos.effect{
    name = "Invisible",
    category = "Player",
    metaCategory = "Harmless",
    type = "long",
    desc = "You can't be seen.",
    start = function() ENTITY.SET_ENTITY_VISIBLE(chaos.player(), false) end,
    stop = function() ENTITY.SET_ENTITY_VISIBLE(chaos.player(), true) end,
}
