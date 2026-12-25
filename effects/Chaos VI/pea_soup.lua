chaos.effect{
    name = "Pea Soup",
    category = "Weather",
    metaCategory = "Harmless",
    type = "long",
    desc = "Thick fog.",
    start = function() chaos.setWeather("am_veryfoggy") end,
    stop = function() chaos.clearWeather() end,
}
