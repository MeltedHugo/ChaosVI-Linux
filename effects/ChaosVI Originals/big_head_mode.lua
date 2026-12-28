chaos.effect{
    name = "Big Head Mode",
    category = "Player",
    metaCategory = "Harmless",
    type = "long",
    desc = "Everyone's head grows to cartoon size — NPCs, mission characters, and animals too.",
    start = function() chaos.setHead("big", true) end,
    stop = function() chaos.setHead(nil) end,
}
