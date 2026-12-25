-- The map waypoint, read when the effect starts. Its height is only tried first: the ground there wins.
chaos.effect{
    name = "Teleport to Waypoint",
    category = "Teleport",
    metaCategory = "Harmless",
    type = "instant",
    weight = 2,
    desc = "You're taken to the waypoint on your map.",
    start = function()
        local w = MAP._GET_WAYPOINT_COORDS()
        chaos.teleport(w, {name = "the waypoint", mode = "hint"})
    end,
}
