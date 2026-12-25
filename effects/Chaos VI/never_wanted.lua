chaos.effect{
    name = "Never Wanted",
    category = "Player",
    metaCategory = "Harmless",
    type = "long",
    desc = "The police lose interest in you.",
    tick = function() PLAYER.CLEAR_PLAYER_WANTED_LEVEL(chaos.player()) end,
}
