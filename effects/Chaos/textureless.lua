-- Overwrites deferred GBuffer0 albedo to flat grey while keeping normals, lighting, shadows, and UI intact.
chaos.effect{
    name = "Textureless",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Strips surface albedo textures to flat grey while keeping normals, lighting, and shadows.",
    usable = function() return chaos.canTextureless() end,
    start = function() chaos.textureless(true) end,
    tick = function() chaos.textureless(true) end,
    stop = function() chaos.textureless(false) end,
}
