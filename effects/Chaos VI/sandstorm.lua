chaos.effect{
    name = "Sandstorm",
    category = "Weather",
    type = "long",
    desc = "A sandstorm.",
    start = function() chaos.setWeather("sandstorm") end,
    stop = function() chaos.clearWeather() end,
}
