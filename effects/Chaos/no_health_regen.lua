-- Disables passive health regeneration while active; restores normal recharge rate on stop.
chaos.effect{
    name = "No Health Regen",
    category = "Player",
    metaCategory = "Probably Deadly",
    type = "long",
    desc = "Your health stops regenerating.",
    start = function() PLAYER.SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER(0, 0.0) end,
    tick = function() PLAYER.SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER(0, 0.0) end,
    stop = function() PLAYER.SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER(0, 1.0) end,
}
