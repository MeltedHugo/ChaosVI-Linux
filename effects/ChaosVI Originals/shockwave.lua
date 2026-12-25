-- Everyone and every vehicle within 90 m is pushed away from you, harder the closer they are.
local function pushAway(list, c, radius, strength, upShare)
    for _, e in ipairs(list) do
        if e:exists() then
            local p = chaos.coords(e)
            local dx, dy = p.x - c.x, p.y - c.y
            local flat = math.sqrt(dx * dx + dy * dy)
            if flat < 0.05 then dx, dy = 0, 1 else dx, dy = dx / flat, dy / flat end
            local d = math.sqrt((p.x - c.x) ^ 2 + (p.y - c.y) ^ 2 + (p.z - c.z) ^ 2)
            local k = strength * (1 - 0.5 * math.min(1, d / math.max(radius, 0.1)))
            if ENTITY.IS_ENTITY_A_PED(e) then PED.SET_PED_CAN_RAGDOLL(e, true) end
            chaos.push(e, dx * k, dy * k, k * upShare)
        end
    end
end

chaos.effect{
    name = "Shockwave",
    category = "World",
    metaCategory = "Annoying",
    type = "instant",
    desc = "Everything around you is blown away.",
    start = function()
        local c = chaos.coords()
        pushAway(chaos.pedsWide(90, 100), c, 90, 45, 0.35)
        pushAway(chaos.vehiclesWide(90, 80), c, 90, 45, 0.35)
    end,
}
