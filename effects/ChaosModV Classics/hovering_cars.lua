-- Gently hovers nearby vehicles (yours too) about 1 meter off the ground.
local list, nextScan = {}, 0

chaos.effect{
    name = "Hovering Cars",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "short",
    desc = "Vehicles hover just above the pavement.",
    start = function() list, nextScan = {}, 0 end,
    tick = function(dt)
        local now = chaos.now()
        if now >= nextScan then
            nextScan = now + 0.45
            list = chaos.vehiclesWide(80, 32)
            local mine = chaos.vehicle()
            if mine then list[#list + 1] = mine end
        end
        local step = math.min(dt or 0.016, 0.05)
        for _, v in ipairs(list) do
            if v:exists() and not ENTITY.IS_ENTITY_DEAD(v) then
                local c = chaos.coords(v)
                local hit, g = chaos.probe(c, chaos.vec(c.x, c.y, c.z - 2.6), v)
                if hit and g then
                    local clearance = c.z - g.z
                    if clearance < 1.35 then
                        local lift = math.min(0.65, (1.4 - clearance) * 9.0 * step)
                        chaos.push(v, 0.0, 0.0, lift * 3.0)
                    end
                end
            end
        end
    end,
    stop = function() list = {} end,
}
