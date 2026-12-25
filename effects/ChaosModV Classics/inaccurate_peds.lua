-- Drops NPC accuracy to zero, makes them fire 85% blanks, and slows their fire rate.
local touched, nextScan = {}, 0

chaos.effect{
    name = "Inaccurate Peds",
    category = "Peds",
    metaCategory = "Harmless",
    type = "short",
    desc = "Stormtrooper aim — NPCs miss almost everything and fire mostly blanks.",
    start = function() touched, nextScan = {}, 0 end,
    tick = function()
        local now = chaos.now()
        if now < nextScan then return end
        nextScan = now + 0.5
        local me = chaos.player()
        for _, p in ipairs(chaos.nearbyPeds(95, 45)) do
            if p:exists() and p ~= me and not PED.IS_PED_A_PLAYER(p) then
                touched[tostring(p)] = p
                PED.SET_PED_ACCURACY(p, 0)
                PED.SET_PED_SHOOT_RATE(p, 20)
                WEAPON.SET_PED_CHANCE_OF_FIRING_BLANKS(p, 0.85, 0.85)
            end
        end
    end,
    stop = function()
        for _, p in pairs(touched) do
            if p and p:exists() then
                PED.SET_PED_ACCURACY(p, 25)
                PED.SET_PED_SHOOT_RATE(p, 50)
                WEAPON.SET_PED_CHANCE_OF_FIRING_BLANKS(p, 0.0, 0.0)
            end
        end
        touched = {}
    end,
}
