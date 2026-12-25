-- Spawns an explosion along your camera aim ray whenever you shoot (safely skips point-blank < 3.5 m).
local nextBoom = 0

local function aimDir()
    local r = CAM.GET_FINAL_RENDERED_CAM_ROT(2)
    local deg = math.abs(r.x) > 6.4 or math.abs(r.y) > 6.4 or math.abs(r.z) > 6.4
    local k = deg and (math.pi / 180.0) or 1.0
    local px, pz = r.x * k, r.z * k
    local cp = math.cos(px)
    return -math.sin(pz) * cp, math.cos(pz) * cp, math.sin(px)
end

chaos.effect{
    name = "Explosive Ammo",
    category = "Player",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "Your bullets explode where you aim.",
    start = function() nextBoom = 0 end,
    tick = function()
        local me = chaos.player()
        if not me:exists() or not PED.IS_PED_SHOOTING(me) then return end
        local now = chaos.now()
        if now < nextBoom then return end
        nextBoom = now + 0.16
        local cam = CAM.GET_FINAL_RENDERED_CAM_COORD()
        local dx, dy, dz = aimDir()
        local far = chaos.vec(cam.x + dx * 150.0, cam.y + dy * 150.0, cam.z + dz * 150.0)
        local ignore = chaos.vehicle() or me
        local hit, where = chaos.probe(cam, far, ignore)
        if not hit or not where then return end
        local c = chaos.coords(me)
        local d2 = (where.x - c.x) ^ 2 + (where.y - c.y) ^ 2 + (where.z - c.z) ^ 2
        if d2 > 12.25 then FIRE.ADD_EXPLOSION(where, 0, 1.0, true, false, 0.25) end
    end,
}
