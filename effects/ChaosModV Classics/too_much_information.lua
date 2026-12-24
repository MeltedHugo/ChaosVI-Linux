-- Floods both sides of the screen with exhaustive live game, player, camera, weapon, and vehicle telemetry.
local nextScan, pedCount, vehCount, propCount = 0, 0, 0, 0

chaos.effect{
    name = "Too Much Information",
    category = "World",
    type = "short",
    desc = "Clogs the screen with massive live game telemetry.",
    start = function() nextScan, pedCount, vehCount, propCount = 0, 0, 0, 0 end,
    tick = function(dt)
        local me = chaos.player()
        if not me:exists() then return end
        local now = chaos.now()
        if now >= nextScan then
            nextScan = now + 0.5
            pedCount = #chaos.pedsWide(150, 120)
            vehCount = #chaos.vehiclesWide(150, 120)
            propCount = #chaos.objects(50, 80)
        end
        local pos = chaos.coords(me)
        local gz = chaos.groundZ(pos) or pos.z
        local hdg = ENTITY.GET_ENTITY_HEADING(me)
        local erot = ENTITY.GET_ENTITY_ROTATION(me, 2)
        local mover = chaos.mover()
        local spd = mover:exists() and ENTITY.GET_ENTITY_SPEED(mover) or 0.0
        local hp = ENTITY.GET_ENTITY_HEALTH(me)
        local maxHp = ENTITY.GET_ENTITY_MAX_HEALTH(me, false)
        local stars = PLAYER.GET_PLAYER_WANTED_LEVEL(me)
        local hr, mn, sc = CLOCK.GET_CLOCK_HOURS(), CLOCK.GET_CLOCK_MINUTES(), CLOCK.GET_CLOCK_SECONDS()
        local dy, mo, yr = CLOCK.GET_CLOCK_DAY_OF_MONTH(), CLOCK.GET_CLOCK_MONTH(), CLOCK.GET_CLOCK_YEAR()
        local w = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me)
        local armed = WEAPON.IS_PED_ARMED(me, 7)
        local rel = PED.IS_PED_RELOADING(me)
        local shoot = PED.IS_PED_SHOOTING(me)
        local rag = PED.IS_PED_RAGDOLL(me)
        local spr = TASK.IS_PED_SPRINTING(me)
        local jmp = PED.IS_PED_JUMPING(me)
        local air = ENTITY.IS_ENTITY_IN_AIR(mover)
        local wat = ENTITY.IS_ENTITY_IN_WATER(mover)
        local camC = CAM.GET_FINAL_RENDERED_CAM_COORD()
        local camR = CAM.GET_FINAL_RENDERED_CAM_ROT(2)
        local fov = CAM.GET_FINAL_RENDERED_CAM_FOV()
        local relH = CAM.GET_GAMEPLAY_CAM_RELATIVE_HEADING()
        local relP = CAM.GET_GAMEPLAY_CAM_RELATIVE_PITCH()
        local fps = (dt and dt > 0.0005) and math.floor(1.0 / dt + 0.5) or 0
        local ms = (dt or 0.016) * 1000.0
        local pModel = ENTITY.GET_ENTITY_MODEL(me)

        chaos.drawRect(0.010, 0.020, 0.345, 0.420, 0x0A0E14CC)
        local left = {
            "=== PLAYER & WORLD TELEMETRY ===",
            string.format("POS: X=%.2f Y=%.2f Z=%.2f", pos.x, pos.y, pos.z),
            string.format("GND_Z: %.2f | ALT: %.2f m | HDG: %.1f deg", gz, pos.z - gz, hdg),
            string.format("ROT: P=%.1f R=%.1f Y=%.1f | MODEL: 0x%08X", erot.x, erot.y, erot.z, pModel),
            string.format("SPD: %.2f m/s | %.1f km/h | %.1f mph", spd, spd * 3.6, spd * 2.23694),
            string.format("HP: %d / %d | GOD: %s | WANTED: %d*", hp, maxHp, tostring(chaos.godMode()), stars),
            string.format("FPS: %d | DT: %.2f ms | UPTIME: %.1fs", fps, ms, now),
            string.format("FLAGS: AIR=%s WAT=%s RAG=%s SPR=%s JMP=%s",
                air and "1" or "0", wat and "1" or "0", rag and "1" or "0", spr and "1" or "0", jmp and "1" or "0"),
            string.format("WEAP: 0x%08X | ARMED=%s REL=%s FIRE=%s",
                w or 0, armed and "1" or "0", rel and "1" or "0", shoot and "1" or "0"),
            string.format("WORLD CLOCK: %04d-%02d-%02d %02d:%02d:%02d", yr, mo, dy, hr, mn, sc),
            string.format("POOL NEARBY: PEDS=%d | VEHS=%d | PROPS=%d", pedCount, vehCount, propCount),
            string.format("WAYPOINT: %s | KO: %s | TP: %s",
                HUD.IS_WAYPOINT_ACTIVE() and "SET" or "NONE", tostring(chaos.knockedOut()), tostring(chaos.teleporting())),
        }
        for i, line in ipairs(left) do
            chaos.drawText(line, 0.018, 0.026 + (i - 1) * 0.032, 0.017, i == 1 and 0xFF4FA3FF or 0xB8F0D8FF, 0)
        end

        chaos.drawRect(0.645, 0.020, 0.345, 0.315, 0x0A0E14CC)
        local v = chaos.vehicle()
        local right = {
            "=== CAMERA & VEHICLE TELEMETRY ===",
            string.format("CAM POS: %.1f, %.1f, %.1f", camC.x, camC.y, camC.z),
            string.format("CAM ROT: %.1f, %.1f, %.1f | FOV: %.1f", camR.x, camR.y, camR.z, fov),
            string.format("CAM REL: H=%.1f P=%.1f | GP=%s", relH, relP, CAM.IS_GAMEPLAY_CAM_RENDERING() and "1" or "0"),
        }
        if v and v:exists() then
            local vMod = ENTITY.GET_ENTITY_MODEL(v)
            local vMax = VEHICLE.GET_VEHICLE_ESTIMATED_MAX_SPEED(v)
            local bHp = VEHICLE.GET_VEHICLE_BODY_HEALTH(v)
            local eHp = VEHICLE.GET_VEHICLE_ENGINE_HEALTH(v)
            local allW = VEHICLE.IS_VEHICLE_ON_ALL_WHEELS(v)
            local sir = VEHICLE.IS_VEHICLE_SIREN_ON(v)
            local drv = VEHICLE.IS_VEHICLE_DRIVEABLE(v, false, false)
            right[#right + 1] = string.format("VEH MODEL: 0x%08X | LOCK: %d", vMod, VEHICLE.GET_VEHICLE_DOOR_LOCK_STATUS(v))
            right[#right + 1] = string.format("VEH HP: BODY=%.0f | ENG=%.0f | EST_MAX=%.1f m/s", bHp, eHp, vMax)
            right[#right + 1] = string.format("VEH STATE: ALL_WHL=%s | SIREN=%s | DRIVABLE=%s",
                allW and "1" or "0", sir and "1" or "0", drv and "1" or "0")
            right[#right + 1] = string.format("PASSENGERS MAX: %d | ALARM=%s",
                VEHICLE.GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v), VEHICLE.IS_VEHICLE_ALARM_ACTIVATED(v) and "1" or "0")
        else
            right[#right + 1] = "VEHICLE: NONE (ON FOOT)"
            right[#right + 1] = "SEAT: N/A | ENGINE: OFF"
        end
        for i, line in ipairs(right) do
            chaos.drawText(line, 0.653, 0.026 + (i - 1) * 0.032, 0.017, i == 1 and 0x3DA5FFFF or 0xE6EEF8FF, 0)
        end
    end,
}
