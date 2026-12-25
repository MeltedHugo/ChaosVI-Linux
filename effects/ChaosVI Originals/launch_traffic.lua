-- Every 0.75 s, the vehicles within 300 m (up to 120, not yours) that are on the ground and haven't gone up in the last
-- 4 s are thrown up, so new ones go as you come near.
local launched, nextLaunch, count = {}, 0, 0

chaos.effect{
    name = "Launch Traffic",
    category = "Vehicles",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "Every vehicle around you is thrown high into the sky, and every one you come near after.",
    start = function() launched, nextLaunch, count = {}, 0, 0 end,
    tick = function()
        local now = chaos.now()
        if now < nextLaunch then return end
        nextLaunch = now + 0.75
        for key, t in pairs(launched) do
            if now - t > 4 then launched[key] = nil end
        end
        local mine = chaos.vehicle()
        for _, v in ipairs(chaos.vehiclesWide(300, 120)) do
            local key = tostring(v)
            if v ~= mine and v:exists() and not launched[key] and not ENTITY.IS_ENTITY_IN_AIR(v) then
                chaos.push(v, math.random() * 10 - 5, math.random() * 10 - 5, 34)
                launched[key] = now
                count = count + 1
            end
        end
    end,
    stop = function()
        chaos.log("Launch Traffic over: " .. count .. " launches")
        launched = {}
    end,
}
