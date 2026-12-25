chaos.effect{
    name = "Most Wanted",
    category = "Player",
    metaCategory = "Certainly Deadly",
    type = "instant",
    desc = "Five stars.",
    start = function()
        local p = chaos.player()
        PLAYER.CLEAR_PLAYER_WANTED_LEVEL(p)
        PLAYER.VI_RAISE_PLAYER_WANTED_LEVEL(p, 5)
    end,
}
