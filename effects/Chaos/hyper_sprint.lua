-- Boosts your on-foot running & sprinting speed smoothly along movement input while keeping full sprint animation.
chaos.effect{
    name = "Hyper Sprint",
    category = "Player",
    metaCategory = "Harmless",
    type = "short",
    desc = "Usain Bolt sprint speed on foot with full sprinting animation and steering.",
    usable = function() return chaos.vehicle() == nil end,
    tick = function(dt)
        local me = chaos.player()
        if chaos.inCutscene() or not me:exists() or chaos.vehicle() or PED.IS_PED_DEAD_OR_DYING(me, true)
            or ENTITY.IS_ENTITY_IN_AIR(me) or ENTITY.IS_ENTITY_IN_WATER(me) or PED.IS_PED_RAGDOLL(me) then
            return
        end
        if PLAYER.IS_PLAYER_FREE_AIMING(PLAYER.GET_PLAYER_INDEX()) then return end
        local fwd = -PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_UD")
        local strafe = PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_LR")
        local mag = math.sqrt(fwd * fwd + strafe * strafe)
        if mag < 0.2 then return end
        if not TASK.IS_PED_RUNNING(me) and not TASK.IS_PED_SPRINTING(me) and not PAD.IS_CONTROL_PRESSED(0, "INPUT_SPRINT") then
            return
        end
        local r = CAM.GET_FINAL_RENDERED_CAM_ROT(2)
        local deg = math.abs(r.x) > 6.4 or math.abs(r.y) > 6.4 or math.abs(r.z) > 6.4
        local rz = r.z * (deg and (math.pi / 180.0) or 1.0)
        local fx, fy = -math.sin(rz), math.cos(rz)
        local rx, ry = math.cos(rz), math.sin(rz)
        local dx, dy = (fx * fwd + rx * strafe) / mag, (fy * fwd + ry * strafe) / mag
        local sprinting = TASK.IS_PED_SPRINTING(me) or PAD.IS_CONTROL_PRESSED(0, "INPUT_SPRINT")
        local boost = sprinting and 11.5 or 4.5
        local step = math.min(dt or 0.016, 0.05)
        local c = chaos.coords(me)
        local nx, ny = c.x + dx * boost * step, c.y + dy * boost * step
        if chaos.probe(chaos.vec(c.x, c.y, c.z + 0.25), chaos.vec(nx + dx * 0.65, ny + dy * 0.65, c.z + 0.25), me) then
            return
        end
        local hitG, gpos = chaos.probe(chaos.vec(nx, ny, c.z + 1.0), chaos.vec(nx, ny, c.z - 2.2), me)
        local nz = (hitG and gpos) and (gpos.z + 1.02) or c.z
        if math.abs(nz - c.z) <= 1.2 then
            ENTITY.SET_ENTITY_COORDS_NO_OFFSET(me, chaos.vec(nx, ny, nz), false, false, false, -1.0)
        end
    end,
}
