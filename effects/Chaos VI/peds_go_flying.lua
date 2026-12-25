-- Every 1.5 s, everyone on foot within 150 m (up to 80) is knocked down and thrown away from you, high (chaos.throw:
-- they get up again after). Anyone thrown waits 6 s before they can be thrown again.
local recent, total, nextThrow = {}, 0, 0

chaos.effect{
    name = "Peds Go Flying",
    category = "Peds",
    metaCategory = "Harmless",
    type = "short",
    desc = "Everyone on foot around you is knocked off their feet and sent flying, high and away from you, and anyone who comes near after.",
    start = function() recent, total, nextThrow = {}, 0, 0 end,
    tick = function()
        local now = chaos.now()
        if now < nextThrow then return end
        nextThrow = now + 1.5
        for key, t in pairs(recent) do
            if now - t > 6 then recent[key] = nil end
        end
        local me = chaos.player()
        local c = chaos.coords()
        for _, p in ipairs(chaos.pedsWide(150, 80)) do
            local key = tostring(p)
            if p ~= me and not recent[key] and p:exists() and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false)
                and not PED.IS_PED_DEAD_OR_DYING(p, true) then
                local at = chaos.coords(p)
                local dx, dy = at.x - c.x, at.y - c.y
                local l = math.sqrt(dx * dx + dy * dy)
                if l < 0.5 then
                    local a = math.random() * 2 * math.pi
                    dx, dy = math.cos(a), math.sin(a)
                else
                    dx, dy = dx / l, dy / l
                end
                local out = 10 + math.random() * 8
                chaos.throw(p, chaos.vec(dx * out + math.random() * 6 - 3, dy * out + math.random() * 6 - 3, 24 + math.random() * 8))
                recent[key] = now
                total = total + 1
            end
        end
    end,
    stop = function()
        chaos.log("Peds Go Flying over: " .. total .. " thrown")
        recent = {}
    end,
}
