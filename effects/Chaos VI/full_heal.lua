chaos.effect{
    name = "Full Heal",
    category = "Player",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Health back to full.",
    start = function()
        local p = chaos.player()
        ENTITY.SET_ENTITY_HEALTH(p, ENTITY.GET_ENTITY_MAX_HEALTH(p, false), nil, false, false)
    end,
}
