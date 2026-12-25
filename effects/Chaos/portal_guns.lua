-- Teleports you to wherever your bullets land (guarded outside cutscenes/vehicles).
local nextPortal = 0

local function aimDir()
    local r = CAM.GET_FINAL_RENDERED_CAM_ROT(2)
    local deg = math.abs(r.x) > 6.4 or math.abs(r.y) > 6.4 or math.abs(r.z) > 6.4
    local k = deg and (math.pi / 180.0) or 1.0
    local px, pz = r.x * k, r.z * k
    local cp = math.cos(px)
    return -math.sin(pz) * cp, math.cos(pz) * cp, math.sin(px)
end

chaos.effect{
    name = "Portal Guns",
    category = "Player",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "Your bullets teleport you to where they hit.",
    usable = function() return chaos.canTeleport() end,
    start = function() nextPortal = 0 end,
    tick = function()
        local me = chaos.player()
        if not me:exists() or not PED.IS_PED_SHOOTING(me) then return end
        if not chaos.canTeleport() or chaos.teleporting() then return end
        local now = chaos.now()
        if now < nextPortal then return end
        local cam = CAM.GET_FINAL_RENDERED_CAM_COORD()
        local dx, dy, dz = aimDir()
        local far = chaos.vec(cam.x + dx * 160.0, cam.y + dy * 160.0, cam.z + dz * 160.0)
        local hit, where = chaos.probe(cam, far, chaos.vehicle() or me)
        if not hit or not where then return end
        nextPortal = now + 0.75
        chaos.teleport(chaos.vec(where.x - dx * 0.8, where.y - dy * 0.8, where.z + 0.4), {mode = "hint"})
    end,
}
