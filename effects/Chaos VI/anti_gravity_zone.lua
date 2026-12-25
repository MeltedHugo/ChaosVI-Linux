-- People and vehicles within 35 m (up to 50) lose their gravity and rise 15 m, then hang there. Vehicles keep their
-- gravity off once lifted; people get theirs back from the ragdoll, so they're carried up every frame.
local lift, ceiling = 6, 15
local floaters, count, nextScan = {}, 0, 0

local function add(e, isPed)
    local key = tostring(e)
    if floaters[key] or count >= 50 then return end
    ENTITY.SET_ENTITY_HAS_GRAVITY(e, false)
    if isPed then PED.SET_PED_CAN_RAGDOLL(e, true) end
    chaos.push(e, 0, 0, lift)
    floaters[key] = {e = e, baseZ = chaos.coords(e).z, kicked = chaos.now(), ped = isPed}
    count = count + 1
end

chaos.effect{
    name = "Anti-Gravity Zone",
    category = "World",
    metaCategory = "Difficult",
    type = "short",
    desc = "People and vehicles around you float up and hang in the air.",
    start = function() floaters, count, nextScan = {}, 0, 0 end,
    tick = function()
        local now = chaos.now()
        if now >= nextScan then
            nextScan = now + 0.2
            for key, f in pairs(floaters) do
                if not f.e:exists() then floaters[key] = nil; count = count - 1 end
            end
            local me = chaos.player()
            local mine = chaos.vehicle()
            for _, p in ipairs(chaos.nearbyPeds(35, 30)) do
                if p ~= me and p:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p) then add(p, true) end
            end
            for _, v in ipairs(chaos.nearbyVehicles(35, 20)) do
                if v ~= mine and v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then add(v, false) end
            end
        end
        for _, f in pairs(floaters) do
            if f.e:exists() then
                local z = chaos.coords(f.e).z
                local atTop = z >= f.baseZ + ceiling
                if not f.ped then
                    if atTop then
                        ENTITY.SET_ENTITY_VELOCITY(f.e, chaos.vec(0, 0, 0))
                    elseif z < f.baseZ + 0.5 and now - f.kicked > 0.6 then
                        chaos.push(f.e, 0, 0, lift)
                        f.kicked = now
                    end
                elseif z < f.baseZ + 0.5 and not PED.IS_PED_RAGDOLL(f.e) and now - f.kicked > 0.6 then
                    chaos.push(f.e, 0, 0, lift)
                    f.kicked = now
                else
                    ENTITY.SET_ENTITY_VELOCITY(f.e, chaos.vec(0, 0, atTop and 0 or lift))
                end
            end
        end
    end,
    stop = function()
        for _, f in pairs(floaters) do
            if f.e:exists() then ENTITY.SET_ENTITY_HAS_GRAVITY(f.e, true) end
        end
        floaters, count = {}, 0
    end,
}
