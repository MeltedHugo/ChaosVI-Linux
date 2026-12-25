-- Cycles through verified weather types every 4 seconds; restores normal weather cycle on stop.
local weathers = {"am_thunder_storm", "am_hurricane", "sandstorm", "am_veryfoggy"}
local nextChange, idx = 0, 0

chaos.effect{
    name = "Weather Roulette",
    category = "Weather",
    metaCategory = "Harmless",
    type = "short",
    desc = "The weather goes haywire and keeps changing every few seconds.",
    start = function() nextChange, idx = 0, math.random(#weathers) end,
    tick = function()
        local now = chaos.now()
        if now < nextChange then return end
        nextChange = now + 4.0
        idx = (idx % #weathers) + 1
        chaos.setWeather(weathers[idx])
    end,
    stop = function() chaos.clearWeather() end,
}
