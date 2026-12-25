chaos.effect{
    name = "Hurricane",
    category = "Weather",
    metaCategory = "Harmless",
    type = "long",
    desc = "Hurricane weather.",
    start = function() chaos.setWeather("am_hurricane") end,
    stop = function() chaos.clearWeather() end,
}
