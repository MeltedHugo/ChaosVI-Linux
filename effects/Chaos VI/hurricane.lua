chaos.effect{
    name = "Hurricane",
    category = "Weather",
    type = "long",
    desc = "Hurricane weather.",
    start = function() chaos.setWeather("am_hurricane") end,
    stop = function() chaos.clearWeather() end,
}
