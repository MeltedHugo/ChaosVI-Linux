chaos.effect{
    name = "Random Upgrade Traffic",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "short",
    desc = "Every vehicle within 200 m, and every one you come near, gets random parts: body kit, rims, tires, paint, livery...",
    start = function() chaos.upgradeTraffic(true) end,
    stop = function() chaos.upgradeTraffic(false) end,
}
