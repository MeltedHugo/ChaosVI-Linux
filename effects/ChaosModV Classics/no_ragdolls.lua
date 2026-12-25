-- Disables ragdolling on the player and nearby peds until stopped.
local touched, nextScan = {}, 0

chaos.effect{
    name = "No Ragdolls",
    category = "Player",
    metaCategory = "Harmless",
    type = "short",
    desc = "Neither you nor nearby NPCs can ragdoll.",
    start = function() touched, nextScan = {}, 0 end,
    tick = function()
        local me = chaos.player()
        if me:exists() then PED.SET_PED_CAN_RAGDOLL(me, false) end
        local now = chaos.now()
        if now >= nextScan then
            nextScan = now + 0.5
            for _, p in ipairs(chaos.nearbyPeds(60, 40)) do
                if p:exists() and p ~= me then
                    touched[tostring(p)] = p
                    PED.SET_PED_CAN_RAGDOLL(p, false)
                end
            end
        end
    end,
    stop = function()
        local me = chaos.player()
        if me:exists() then PED.SET_PED_CAN_RAGDOLL(me, true) end
        for _, p in pairs(touched) do
            if p and p:exists() then PED.SET_PED_CAN_RAGDOLL(p, true) end
        end
        touched = {}
    end,
}
