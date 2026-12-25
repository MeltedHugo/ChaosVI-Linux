-- Every 5-9 s you blink 15-70 m in a random direction (ChaosVI.hop in _teleports.lua).
local nextHop = 0

chaos.effect{
    name = "Teleporter Malfunction",
    category = "Teleport",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "You keep blinking to random spots around the area.",
    start = function() nextHop = 0 end,
    tick = function()
        if chaos.now() < nextHop or chaos.teleporting() or chaos.now() < ChaosVI.holdUntil then return end
        nextHop = chaos.now() + 5 + math.random() * 4  -- v0.14.6: was 1.5-3.5 s
        ChaosVI.hop(15, 70)
    end,
}
