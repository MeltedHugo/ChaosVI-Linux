-- Blacks out everything outside a tight center circle via Vulkan pre-upscale post-processing.
chaos.effect{
    name = "Literal Tunnel Vision",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "You can only see through a small peephole in the center.",
    start = function() chaos.screenFx("tunnel_vision", true) end,
    tick = function() chaos.screenFx("tunnel_vision", true) end,
    stop = function() chaos.screenFx("tunnel_vision", false) end,
}
