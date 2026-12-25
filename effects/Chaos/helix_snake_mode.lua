-- Pressing movement keys flings you physically in the camera direction with safe ragdoll landings.
local cooldown = 0

chaos.effect{
    name = "HelixSnake Mode",
    category = "Player",
    metaCategory = "Difficult",
    type = "short",
    desc = "Movement inputs physically launch you in camera direction.",
    start = function() cooldown = 0 end,
    tick = function()
        local me = chaos.player()
        if chaos.inCutscene() or not me:exists() or chaos.vehicle() or chaos.knockedOut() or PED.IS_PED_DEAD_OR_DYING(me, true) then return end
        local now = chaos.now()
        if now < cooldown then return end
        local fwd = -PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_UD")
        local strafe = PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_LR")
        local jump = PAD.IS_CONTROL_PRESSED(0, "INPUT_JUMP") and 1.0 or 0.0
        local mag = math.sqrt(fwd * fwd + strafe * strafe)
        if mag < 0.45 and jump == 0.0 then return end
        local r = CAM.GET_FINAL_RENDERED_CAM_ROT(2)
        local deg = math.abs(r.x) > 6.4 or math.abs(r.y) > 6.4 or math.abs(r.z) > 6.4
        local rz = r.z * (deg and (math.pi / 180.0) or 1.0)
        local fx, fy = -math.sin(rz), math.cos(rz)
        local rx, ry = math.cos(rz), math.sin(rz)
        local vx = (fx * fwd + rx * strafe) * 14.0
        local vy = (fy * fwd + ry * strafe) * 14.0
        local vz = 4.5 + jump * 9.0
        cooldown = now + 1.1
        chaos.throw(me, chaos.vec(vx, vy, vz))
    end,
}
