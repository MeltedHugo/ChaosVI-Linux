-- The game's raise command only raises, so the level is cleared first and then raised to the new one.
chaos.effect{
    name = "Wanted: +2 Stars",
    category = "Player",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "The police take an interest.",
    start = function()
        local p = chaos.player()
        local target = math.min(5, PLAYER.GET_PLAYER_WANTED_LEVEL(p) + 2)
        PLAYER.CLEAR_PLAYER_WANTED_LEVEL(p)
        PLAYER.VI_RAISE_PLAYER_WANTED_LEVEL(p, target)
    end,
}
