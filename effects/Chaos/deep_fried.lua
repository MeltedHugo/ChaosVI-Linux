-- Deep-fries the screen via Vulkan pre-upscale post-processing (extreme contrast, saturation, and edge crunch).
chaos.effect{
    name = "Deep Fried",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Cranks contrast, saturation, and crunch to meme levels.",
    start = function() chaos.deepFry(true, 1.0) end,
    tick = function() chaos.deepFry(true, 1.0) end,
    stop = function() chaos.deepFry(false) end,
}
