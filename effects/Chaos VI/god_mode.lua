-- chaos.godMode rather than SET_ENTITY_INVINCIBLE alone: the safe landing after a yeet then leaves it on.

chaos.effect{
    name = "God Mode",
    category = "Player",
    metaCategory = "Harmless",
    type = "short",
    desc = "Nothing hurts you for a while.",
    start = function() chaos.godMode(true) end,
    stop = function() chaos.godMode(false) end,
}
