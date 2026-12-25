-- Gives nearby NPCs 100% accuracy and rapid fire rate while active.
local touched, nextScan = {}, 0

chaos.effect{
    name = "Aimbot Peds",
    category = "Peds",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "NPCs never miss a shot.",
    start = function() touched, nextScan = {}, 0 end,
    tick = function()
        local now = chaos.now()
        if now < nextScan then return end
        nextScan = now + 0.5
        local me = chaos.player()
        for _, p in ipairs(chaos.nearbyPeds(90, 40)) do
            if p:exists() and p ~= me and not PED.IS_PED_A_PLAYER(p) then
                touched[tostring(p)] = p
                PED.SET_PED_ACCURACY(p, 100)
                PED.SET_PED_SHOOT_RATE(p, 100)
            end
        end
    end,
    stop = function()
        for _, p in pairs(touched) do
            if p and p:exists() then
                PED.SET_PED_ACCURACY(p, 25)
                PED.SET_PED_SHOOT_RATE(p, 50)
            end
        end
        touched = {}
    end,
}
