-- Launches your jumps high into the air with wall/floor collision probes and fall protection.
local flying, vx, vy, vz, safeOn, prevJump = false, 0, 0, 0, false, false

local function endFlight(me)
    flying = false
    if safeOn then
        safeOn = false
        if not chaos.godMode() and me and me:exists() then ENTITY.SET_ENTITY_INVINCIBLE(me, false) end
    end
end

chaos.effect{
    name = "Super Jump",
    category = "Player",
    metaCategory = "Harmless",
    type = "long",
    desc = "Jumping launches you sky-high (you land safely).",
    start = function() flying, vx, vy, vz, safeOn, prevJump = false, 0, 0, 0, false, false end,
    tick = function(dt)
        local me = chaos.player()
        if chaos.inCutscene() or not me:exists() or chaos.vehicle() or PED.IS_PED_DEAD_OR_DYING(me, true) or ENTITY.IS_ENTITY_IN_WATER(me) then
            endFlight(me)
            prevJump = false
            return
        end
        local jumping = PED.IS_PED_JUMPING(me)
        if jumping and not prevJump and not flying then
            local fw = ENTITY.GET_ENTITY_FORWARD_VECTOR(me)
            local spd = math.max(4.0, ENTITY.GET_ENTITY_SPEED(me))
            vx, vy, vz = fw.x * spd * 1.3, fw.y * spd * 1.3, 19.5
            flying = true
            if not chaos.godMode() then
                ENTITY.SET_ENTITY_INVINCIBLE(me, true)
                safeOn = true
            end
        end
        prevJump = jumping
        if not flying then return end
        local step = math.min(dt or 0.016, 0.05)
        vz = vz - 9.8 * 0.75 * step
        local at = chaos.coords(me)
        local to = chaos.vec(at.x + vx * step, at.y + vy * step, at.z + vz * step)
        local hs = math.sqrt(vx * vx + vy * vy)
        if hs > 0.1 then
            local hitW = chaos.probe(at, chaos.vec(to.x + vx / hs * 0.55, to.y + vy / hs * 0.55, at.z), me)
            if hitW then vx, vy, to.x, to.y = 0, 0, at.x, at.y end
        end
        if vz > 0 then
            local hitC = chaos.probe(at, chaos.vec(to.x, to.y, to.z + 1.0), me)
            if hitC then vz, to.z = 0, at.z end
        else
            local hitF, fpos = chaos.probe(at, chaos.vec(to.x, to.y, to.z - 1.15), me)
            if hitF and fpos then
                ENTITY.SET_ENTITY_COORDS_NO_OFFSET(me, chaos.vec(to.x, to.y, fpos.z + 1.03), false, false, false, -1.0)
                ENTITY.SET_ENTITY_VELOCITY(me, chaos.vec(0, 0, 0))
                endFlight(me)
                return
            end
        end
        ENTITY.SET_ENTITY_COORDS_NO_OFFSET(me, to, false, false, false, -1.0)
        ENTITY.SET_ENTITY_VELOCITY(me, chaos.vec(vx, vy, vz))
    end,
    stop = function() endFlight(chaos.player()) end,
}
