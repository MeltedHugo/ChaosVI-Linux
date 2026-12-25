-- Firing a gun spawns a compact vehicle 6.5m in front of you (never inside you) and launches it along your aim line.
local models = {"caddy", "airtug", "stanier", "buffalo"}
local active, busy, nextShot, spawned = false, false, 0, {}

local function aimDir()
    local r = CAM.GET_FINAL_RENDERED_CAM_ROT(2)
    local deg = math.abs(r.x) > 6.4 or math.abs(r.y) > 6.4 or math.abs(r.z) > 6.4
    local k = deg and (math.pi / 180.0) or 1.0
    local px, pz = r.x * k, r.z * k
    local cp = math.cos(px)
    return -math.sin(pz) * cp, math.cos(pz) * cp, math.sin(px)
end

local function cleanupAll()
    for _, v in ipairs(spawned) do
        if v and v:exists() then chaos.remove(v) end
    end
    spawned = {}
end

chaos.effect{
    name = "Vehicular Bullets",
    category = "Player",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "Your guns shoot vehicles instead of bullets.",
    start = function() active, busy, nextShot, spawned = true, false, 0, {} end,
    tick = function()
        if not active or busy then return end
        local me = chaos.player()
        if not me:exists() or not PED.IS_PED_SHOOTING(me) then return end
        local now = chaos.now()
        if now < nextShot then return end
        nextShot, busy = now + 0.5, true
        chaos.run(function()
            if active then
                local p = chaos.player()
                if p:exists() then
                    local base = chaos.coords(p)
                    local dx, dy, dz = aimDir()
                    while #spawned >= 4 do
                        local old = table.remove(spawned, 1)
                        if old and old:exists() then chaos.remove(old) end
                    end
                    local at = chaos.vec(base.x + dx * 6.5, base.y + dy * 6.5, base.z + dz * 6.5 + 1.0)
                    local r = CAM.GET_FINAL_RENDERED_CAM_ROT(2)
                    local v = chaos.spawnVehicle(models[math.random(#models)], at, r.z)
                    if v and v:exists() then
                        if not active then chaos.remove(v)
                        else
                            spawned[#spawned + 1] = v
                            ENTITY.SET_ENTITY_VISIBLE(v, true)
                            ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(v, p, false)
                            ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(p, v, false)
                            local mine = chaos.vehicle()
                            if mine and mine:exists() then
                                ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(v, mine, false)
                                ENTITY.SET_ENTITY_NO_COLLISION_ENTITY(mine, v, false)
                            end
                            ENTITY.SET_ENTITY_VELOCITY(v, chaos.vec(dx * 55.0, dy * 55.0, dz * 55.0))
                        end
                    end
                end
            end
            busy = false
        end)
    end,
    stop = function()
        active = false
        cleanupAll()
    end,
}
