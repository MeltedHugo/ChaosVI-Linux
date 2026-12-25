-- Launches nearby traffic cars sideways while spinning wildly like chaotic pinballs.
local list, touched, nextScan = {}, {}, 0

chaos.effect{
    name = "Pinball",
    category = "Vehicles",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "Traffic cars spin violently and rocket across the road like pinballs.",
    start = function() list, touched, nextScan = {}, {}, 0 end,
    tick = function()
        local now = chaos.now()
        if now >= nextScan then
            nextScan = now + 0.45
            list = chaos.vehiclesWide(140, 36)
        end
        local me, mine = chaos.player(), chaos.vehicle()
        for _, v in ipairs(list) do
            if v ~= mine and v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v)
                and not PED.IS_PED_IN_VEHICLE(me, v, false, false, false) then
                ENTITY.SET_ENTITY_ANGULAR_VELOCITY(v, chaos.vec(0.0, 0.0, 11.0))
                local k = tostring(v)
                if not touched[k] or now >= touched[k] then
                    touched[k] = now + 1.2
                    local a = math.random() * 2.0 * math.pi
                    local spd = 16.0 + math.random() * 12.0
                    chaos.push(v, math.cos(a) * spd, math.sin(a) * spd, 1.5)
                end
            end
        end
    end,
    stop = function() list, touched = {}, {} end,
}
