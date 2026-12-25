chaos.effect{
    name = "Thunderstorm",
    category = "Weather",
    metaCategory = "Harmless",
    type = "long",
    desc = "A thunderstorm rolls in.",
    start = function() chaos.setWeather("am_thunder_storm") end,
    stop = function() chaos.clearWeather() end,  -- back to the game's own weather
}
