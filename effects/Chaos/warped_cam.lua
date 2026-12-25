-- Pulses the viewport between fisheye and pincushion lens warp.
chaos.effect{
    name = "Warped Cam",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Pulses the screen between extreme fisheye and pincushion lens warp.",
    start = function() chaos.screenFx("warped_cam", true) end,
    tick = function() chaos.screenFx("warped_cam", true) end,
    stop = function() chaos.screenFx("warped_cam", false) end,
}
