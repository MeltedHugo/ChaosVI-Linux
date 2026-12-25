chaos.effect{
    name = "Sandstorm",
    category = "Weather",
    metaCategory = "Harmless",
    type = "long",
    desc = "A sandstorm.",
    start = function() chaos.setWeather("sandstorm") end,
    stop = function() chaos.clearWeather() end,
}
