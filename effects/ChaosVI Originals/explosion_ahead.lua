chaos.effect{
    name = "Explosion Ahead",
    category = "World",
    metaCategory = "Probably Deadly",
    type = "instant",
    desc = "A small explosion 15 m in front of you.",
    start = function()
        local at = ENTITY.GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(chaos.player(), chaos.vec(0, 15, 0))
        FIRE.ADD_EXPLOSION(at, 0, 1.0, true, false, 1.0)
    end,
}
