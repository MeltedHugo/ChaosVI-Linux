-- Floods almost the entire screen with 6 dense live in-game telemetry panels (strictly game state, never OS/system data).
local nextScan, pedCount, vehCount, propCount = 0, 0, 0, 0
local nearPeds, nearVehs, nearProps = {}, {}, {}

local function distSq(a, b)
    local dx, dy, dz = a.x - b.x, a.y - b.y, a.z - b.z
    return dx * dx + dy * dy + dz * dz
end

local function bstr(v) return v and "1" or "0" end

local function drawPanel(x, y, w, lines, hdrColor, bodyColor)
    if #lines == 0 then return end
    local lh = 0.0225
    chaos.drawRect(x, y, w, 0.012 + #lines * lh, 0x070B12D8)
    for i, line in ipairs(lines) do
        local isHdr = line:sub(1, 3) == "==="
        chaos.drawText(line, x + 0.005, y + 0.006 + (i - 1) * lh, 0.0145, isHdr and hdrColor or bodyColor, 0)
    end
end

chaos.effect{
    name = "Too Much Information",
    category = "World",
    type = "short",
    desc = "Floods the entire HUD with overwhelming live in-game telemetry.",
    start = function()
        nextScan, pedCount, vehCount, propCount = 0, 0, 0, 0
        nearPeds, nearVehs, nearProps = {}, {}, {}
    end,
    tick = function(dt)
        local me = chaos.player()
        if not me:exists() then return end
        local now = chaos.now()
        local pos = chaos.coords(me)
        if now >= nextScan then
            nextScan = now + 0.40
            local peds = chaos.pedsWide(160, 120)
            local vehs = chaos.vehiclesWide(160, 120)
            local props = chaos.objects(65, 100)
            pedCount, vehCount, propCount = #peds, #vehs, #props
            nearPeds, nearVehs, nearProps = {}, {}, {}
            for i = 1, math.min(6, #peds) do
                local p = peds[i]
                if p and p:exists() then
                    local pc = chaos.coords(p)
                    nearPeds[#nearPeds + 1] = {
                        d = math.sqrt(distSq(pos, pc)),
                        m = ENTITY.GET_ENTITY_MODEL(p) or 0,
                        hp = ENTITY.GET_ENTITY_HEALTH(p) or 0,
                        mhp = ENTITY.GET_ENTITY_MAX_HEALTH(p, false) or 0,
                        spd = ENTITY.GET_ENTITY_SPEED(p) or 0.0,
                        arm = WEAPON.IS_PED_ARMED(p, 7),
                        rag = PED.IS_PED_RAGDOLL(p),
                    }
                end
            end
            for i = 1, math.min(6, #vehs) do
                local q = vehs[i]
                if q and q:exists() then
                    nearVehs[#nearVehs + 1] = {
                        d = math.sqrt(distSq(pos, chaos.coords(q))),
                        m = ENTITY.GET_ENTITY_MODEL(q) or 0,
                        spd = ENTITY.GET_ENTITY_SPEED(q) or 0.0,
                        bhp = VEHICLE.GET_VEHICLE_BODY_HEALTH(q) or 0.0,
                        ehp = VEHICLE.GET_VEHICLE_ENGINE_HEALTH(q) or 0.0,
                        lck = VEHICLE.GET_VEHICLE_DOOR_LOCK_STATUS(q) or 0,
                    }
                end
            end
            for i = 1, math.min(6, #props) do
                local o = props[i]
                if o and o:exists() then
                    local oc = chaos.coords(o)
                    nearProps[#nearProps + 1] = {
                        d = math.sqrt(distSq(pos, oc)),
                        m = ENTITY.GET_ENTITY_MODEL(o) or 0,
                        x = oc.x, y = oc.y, z = oc.z,
                        att = ENTITY.IS_ENTITY_ATTACHED(o),
                    }
                end
            end
        end

        local pid = PLAYER.GET_PLAYER_INDEX()
        local mover = chaos.mover()
        local mPos = chaos.coords(mover)
        local gz = chaos.groundZ(pos) or pos.z
        local hdg = ENTITY.GET_ENTITY_HEADING(me)
        local erot = ENTITY.GET_ENTITY_ROTATION(me, 2)
        local fw = mover:exists() and ENTITY.GET_ENTITY_FORWARD_VECTOR(mover) or chaos.vec(0, 1, 0)
        local spd = mover:exists() and ENTITY.GET_ENTITY_SPEED(mover) or 0.0
        local hp = ENTITY.GET_ENTITY_HEALTH(me)
        local maxHp = ENTITY.GET_ENTITY_MAX_HEALTH(me, false)
        local stam = PED._GET_PED_STAMINA(me)
        local maxStam = PED._GET_PED_MAX_STAMINA(me)
        local dMul = PED._GET_STAMINA_DEPLETION_MULTIPLIER(me)
        local rMul = PED._GET_STAMINA_RECHARGE_MULTIPLIER(me)
        local money = PED.GET_PED_MONEY(me)
        local clean = PED._GET_PED_DAMAGE_CLEANLINESS(me)
        local aiDmg = PED._GET_TOTAL_PED_DAMAGE_FROM_AI(me)
        local stars = PLAYER.GET_PLAYER_WANTED_LEVEL(pid)
        local maxStars = PLAYER.GET_MAX_WANTED_LEVEL()
        local wThresh = PLAYER.GET_WANTED_LEVEL_THRESHOLD(stars)
        local spAmt = PLAYER.VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT(me, 0)
        local spAct = PLAYER.IS_SPECIAL_ABILITY_ACTIVE(me, 0)
        local spEn = PLAYER.IS_SPECIAL_ABILITY_ENABLED(me, 0)
        local charHash = PLAYER.VI_GET_PLAYER_CHARACTER_HASH(pid)
        local pModel = ENTITY.GET_ENTITY_MODEL(me)
        local popType = ENTITY.GET_ENTITY_POPULATION_TYPE(me)
        local proofs = ENTITY.GET_ENTITY_PROOFS(me)
        local alpha = ENTITY.GET_ENTITY_ALPHA(me)
        local upVal = ENTITY.GET_ENTITY_UPRIGHT_VALUE(mover)
        local subLvl = ENTITY.GET_ENTITY_SUBMERGED_LEVEL(mover)
        local colInt = ENTITY._GET_COLLISION_INTENSITY(mover)
        local aglEnt = ENTITY.GET_ENTITY_HEIGHT_ABOVE_GROUND(mover, false)
        local pScript = ENTITY.GET_ENTITY_SCRIPT(me) or 0
        local voice = AUDIO._GET_LAST_PLAYED_SPEECH_FOR_PED(me) or 0

        local hr, mn, sc = CLOCK.GET_CLOCK_HOURS(), CLOCK.GET_CLOCK_MINUTES(), CLOCK.GET_CLOCK_SECONDS()
        local dy, mo, yr = CLOCK.GET_CLOCK_DAY_OF_MONTH(), CLOCK.GET_CLOCK_MONTH(), CLOCK.GET_CLOCK_YEAR()
        local dow = CLOCK.GET_CLOCK_DAY_OF_WEEK()
        local epoch = CLOCK.VI_GET_CLOCK_EPOCH_SECONDS()
        local rain = MISC.GET_RAIN_LEVEL()
        local snow = MISC.GET_SNOW_LEVEL()
        local wind = MISC.GET_WIND_SPEED()
        local fCnt = MISC.GET_FRAME_COUNT()
        local fTime = MISC.GET_FRAME_TIME()
        local gTimer = MISC.GET_GAME_TIMER()
        local nsTimer = MISC._GET_GAME_TIMER_NON_SCALED_CLIPPED()
        local scrUs = MISC.GET_SCRIPT_TIME_WITHIN_FRAME_IN_MICROSECONDS()
        local tcIdx = GRAPHICS.GET_TIMECYCLE_MODIFIER_INDEX()
        local aspect = GRAPHICS._GET_ASPECT_RATIO()
        local musMs = AUDIO.GET_MUSIC_PLAYTIME()
        local radIdx = AUDIO.GET_PLAYER_RADIO_STATION_INDEX()
        local radGen = AUDIO.GET_PLAYER_RADIO_STATION_GENRE()
        local radCnt = AUDIO.GET_NUM_UNLOCKED_RADIO_STATIONS()

        local w = WEAPON._GET_PED_CURRENT_HELD_WEAPON(me) or 0
        local unarmed = WEAPON._GET_DEFAULT_UNARMED_WEAPON_HASH(me) or 0
        local armed = WEAPON.IS_PED_ARMED(me, 7)
        local wReady = WEAPON.IS_PED_WEAPON_READY_TO_SHOOT(me)
        local holst = WEAPON._IS_PED_CURRENT_WEAPON_HOLSTERED(me)
        local aType = WEAPON.GET_PED_AMMO_TYPE_FROM_WEAPON(me, w) or 0
        local ammoTot = (aType ~= 0) and WEAPON.GET_PED_AMMO_BY_TYPE(me, aType) or 0
        local maxClip = (w ~= 0) and WEAPON.GET_MAX_AMMO_IN_CLIP(me, w) or 0

        local air = ENTITY.IS_ENTITY_IN_AIR(mover)
        local wat = ENTITY.IS_ENTITY_IN_WATER(mover)
        local subm = PED.IS_PED_SWIMMING_UNDER_WATER(me)
        local rag = PED.IS_PED_RAGDOLL(me)
        local spr = TASK.IS_PED_SPRINTING(me)
        local run = TASK.IS_PED_RUNNING(me)
        local jmp = PED.IS_PED_JUMPING(me)
        local clm = PED.IS_PED_CLIMBING(me)
        local rel = PED.IS_PED_RELOADING(me)
        local shoot = PED.IS_PED_SHOOTING(me)
        local comb = PED.IS_PED_IN_COMBAT(me, me)
        local melee = PED.IS_PED_IN_MELEE_COMBAT(me)
        local roll = PED.GET_PED_IS_DOING_COMBAT_ROLL(me)
        local drunk = PED._IS_PED_DRUNK(me)
        local drunkLvl = PED._GET_PED_DRUNKNESS(me)
        local fAim = PLAYER.IS_PLAYER_FREE_AIMING(pid)
        local targ = PLAYER.IS_PLAYER_TARGETTING_ANYTHING(pid)
        local arr = PLAYER.IS_PLAYER_BEING_ARRESTED(pid, true)

        local mvX = PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_LR")
        local mvY = PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_UD")
        local lkX = PAD.GET_CONTROL_NORMAL(0, "INPUT_LOOK_LR")
        local lkY = PAD.GET_CONTROL_NORMAL(0, "INPUT_LOOK_UD")
        local atk = PAD.GET_CONTROL_NORMAL(0, "INPUT_ATTACK")
        local aimIn = PAD.GET_CONTROL_NORMAL(0, "INPUT_AIM")
        local sprIn = PAD.GET_CONTROL_NORMAL(0, "INPUT_SPRINT")
        local jmpIn = PAD.GET_CONTROL_NORMAL(0, "INPUT_JUMP")
        local vAcc = PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_ACCELERATE")
        local vBrk = PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_BRAKE")
        local vLr = PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_MOVE_LR")
        local vHb = PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_HANDBRAKE")

        local camC = CAM.GET_FINAL_RENDERED_CAM_COORD()
        local camR = CAM.GET_FINAL_RENDERED_CAM_ROT(2)
        local gpC = CAM.GET_GAMEPLAY_CAM_COORD()
        local gpR = CAM.GET_GAMEPLAY_CAM_ROT(2)
        local fov = CAM.GET_FINAL_RENDERED_CAM_FOV()
        local gpFov = CAM.GET_GAMEPLAY_CAM_FOV()
        local relH = CAM.GET_GAMEPLAY_CAM_RELATIVE_HEADING()
        local relP = CAM.GET_GAMEPLAY_CAM_RELATIVE_PITCH()
        local cGp = CAM.IS_GAMEPLAY_CAM_RENDERING()
        local cAim = CAM.IS_AIM_CAM_ACTIVE()
        local cFpAim = CAM.IS_FIRST_PERSON_AIM_CAM_ACTIVE()
        local cCin = CAM.IS_CINEMATIC_CAM_RENDERING()
        local cShk = CAM.IS_GAMEPLAY_CAM_SHAKING()
        local cHnt = CAM.IS_GAMEPLAY_HINT_ACTIVE()
        local cBeh = CAM.IS_GAMEPLAY_CAM_LOOKING_BEHIND()

        local fps = (dt and dt > 0.0005) and math.floor(1.0 / dt + 0.5) or 0
        local ms = (dt or 0.016) * 1000.0

        local leftCol = {
            "=== [1] PLAYER & PHYSICS STATE ===",
            string.format("POS=(%.3f, %.3f, %.3f)", pos.x, pos.y, pos.z),
            string.format("MOVER=(%.2f, %.2f, %.2f) | GND_Z=%.2f", mPos.x, mPos.y, mPos.z, gz),
            string.format("AGL_Z=%.2f | AGL_ENT=%.2f | SUBM=%.2f | UP=%.2f", pos.z - gz, aglEnt, subLvl, upVal),
            string.format("HDG=%.2f | ROT=(%.2f, %.2f, %.2f)", hdg, erot.x, erot.y, erot.z),
            string.format("FWD=(%.3f, %.3f, %.3f) | COL_INT=%.2f", fw.x, fw.y, fw.z, colInt),
            string.format("SPD=%.2f m/s | %.1f km/h | %.1f mph", spd, spd * 3.6, spd * 2.23694),
            string.format("HP=%d/%d | CLEAN=%d | AI_DMG=%.1f | ALPHA=%d", hp, maxHp, clean, aiDmg, alpha),
            string.format("STAM=%.1f/%.1f (D=%.2f R=%.2f) | SPEC=%.2f [%s/%s]", stam, maxStam, dMul, rMul, spAmt, bstr(spEn), bstr(spAct)),
            string.format("MODEL=0x%08X CHAR=0x%08X SCRIPT=0x%08X", pModel, charHash or 0, pScript),
            string.format("POP=0x%08X PROOFS=0x%08X CASH=$%d VOICE=0x%08X", popType or 0, proofs or 0, money or 0, voice),
            string.format("WANTED=%d/%d* THR=%d | ARR=%s GOD=%s KO=%s TP=%s",
                stars, maxStars, wThresh, bstr(arr), bstr(chaos.godMode()), bstr(chaos.knockedOut()), bstr(chaos.teleporting())),
            string.format("LOCO: AIR=%s WAT=%s SUB=%s RAG=%s RUN=%s SPR=%s JMP=%s CLM=%s",
                bstr(air), bstr(wat), bstr(subm), bstr(rag), bstr(run), bstr(spr), bstr(jmp), bstr(clm)),
            "=== [2] WEAPONS, COMBAT & PAD MATRIX ===",
            string.format("HELD=0x%08X UNARMED=0x%08X RDY=%s HST=%s", w, unarmed, bstr(wReady), bstr(holst)),
            string.format("ARM=%s AMMO_T=0x%08X AMMO=%d CLIP_MAX=%d", bstr(armed), aType, ammoTot, maxClip),
            string.format("CMB=%s MEL=%s ROL=%s REL=%s FIR=%s AIM=%s TRG=%s DRK=%s(%.1f)",
                bstr(comb), bstr(melee), bstr(roll), bstr(rel), bstr(shoot), bstr(fAim), bstr(targ), bstr(drunk), drunkLvl),
            string.format("PAD_FOOT: MV=(%.2f,%.2f) LK=(%.2f,%.2f) ATK=%.1f AIM=%.1f", mvX, mvY, lkX, lkY, atk, aimIn),
            string.format("PAD_MOVE: SPR=%.1f JMP=%.1f | VEH: ACC=%.1f BRK=%.1f LR=%.2f HB=%.1f", sprIn, jmpIn, vAcc, vBrk, vLr, vHb),
            "=== [3] NEARBY PEDS RADAR ===",
        }
        for i = 1, 6 do
            local np = nearPeds[i]
            if np then
                leftCol[#leftCol + 1] = string.format("P%d: %5.1fm M=0x%08X HP=%d/%d S=%.1f A=%s R=%s",
                    i, np.d, np.m, np.hp, np.mhp, np.spd, bstr(np.arm), bstr(np.rag))
            else
                leftCol[#leftCol + 1] = string.format("P%d: -- NO PED IN RANGE --", i)
            end
        end
        drawPanel(0.006, 0.014, 0.342, leftCol, 0xFF4FA3FF, 0xB8F0D8FF)

        local topMid = {
            "=== [4] ENGINE, CLOCK & WORLD ENV ===",
            string.format("FPS=%d DT=%.2fms FRAME_T=%.4f CNT=%d SCR_US=%.0f", fps, ms, fTime, fCnt, scrUs),
            string.format("TIMER=%d NS_TIMER=%d UPTIME=%.2fs ASP=%.3f TC=%d", gTimer, nsTimer, now, aspect, tcIdx),
            string.format("CLOCK %04d-%02d-%02d (D%d) %02d:%02d:%02d EPOCH=%d", yr, mo, dy, dow, hr, mn, sc, epoch),
            string.format("WX: RAIN=%.2f SNOW=%.2f WIND=%.2f | WPT=%s", rain, snow, wind, HUD.IS_WAYPOINT_ACTIVE() and "SET" or "NONE"),
            string.format("AUDIO: RAD=%d GEN=%d UNL=%d MUS_MS=%d", radIdx, radGen, radCnt, musMs),
            string.format("POOLS: PEDS=%d VEHS=%d PROPS=%d | FADE=%s",
                pedCount, vehCount, propCount, CAM.IS_SCREEN_FADED_IN() and "IN" or "OUT"),
        }
        drawPanel(0.352, 0.014, 0.296, topMid, 0xFFD166FF, 0xDCE8F8FF)

        local botMid = {
            "=== [5] NEAREST OBJECTS / PROPS ===",
        }
        for i = 1, 6 do
            local no = nearProps[i]
            if no then
                botMid[#botMid + 1] = string.format("O%d: %5.1fm M=0x%08X ATT=%s (%.0f,%.0f,%.0f)",
                    i, no.d, no.m, bstr(no.att), no.x, no.y, no.z)
            else
                botMid[#botMid + 1] = string.format("O%d: -- NO OBJECT IN RANGE --", i)
            end
        end
        drawPanel(0.352, 0.785, 0.296, botMid, 0xFFD166FF, 0xC8F0E8FF)

        local v = chaos.vehicle()
        local rightCol = {
            "=== [6] CAMERA & VEHICLE TELEMETRY ===",
            string.format("FIN_POS=(%.2f, %.2f, %.2f) GP_POS=(%.2f, %.2f, %.2f)", camC.x, camC.y, camC.z, gpC.x, gpC.y, gpC.z),
            string.format("FIN_ROT=(%.2f, %.2f, %.2f) GP_ROT=(%.2f, %.2f, %.2f)", camR.x, camR.y, camR.z, gpR.x, gpR.y, gpR.z),
            string.format("FOV=%.2f GP_FOV=%.2f REL_H=%.1f REL_P=%.1f BEH=%s", fov, gpFov, relH, relP, bstr(cBeh)),
            string.format("CAM: GP=%s AIM=%s FP=%s CIN=%s SHK=%s HNT=%s",
                bstr(cGp), bstr(cAim), bstr(cFpAim), bstr(cCin), bstr(cShk), bstr(cHnt)),
        }
        if v and v:exists() then
            local vMod = ENTITY.GET_ENTITY_MODEL(v) or 0
            local bHp = VEHICLE.GET_VEHICLE_BODY_HEALTH(v)
            local eHp = VEHICLE.GET_VEHICLE_ENGINE_HEALTH(v)
            local pHp = VEHICLE.GET_VEHICLE_PETROL_TANK_HEALTH(v)
            local vMax = VEHICLE.GET_VEHICLE_ESTIMATED_MAX_SPEED(v)
            local doors = VEHICLE.GET_NUMBER_OF_VEHICLE_DOORS(v)
            local cols = VEHICLE.GET_NUMBER_OF_VEHICLE_COLOURS(v)
            local maxP = VEHICLE.GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v)
            local gear = VEHICLE.GET_LANDING_GEAR_STATE(v)
            local doorStr = ""
            for di = 0, 5 do
                local st = VEHICLE._IS_VEHICLE_DOOR_BROKEN(v, di) and "X"
                    or (VEHICLE.IS_VEHICLE_DOOR_FULLY_OPEN(v, di) and "O" or "C")
                doorStr = doorStr .. string.format("D%d:%s ", di, st)
            end
            local winStr = ""
            for wi = 0, 5 do
                winStr = winStr .. string.format("W%d:%s ", wi, VEHICLE.IS_VEHICLE_WINDOW_INTACT(v, wi) and "1" or "0")
            end
            rightCol[#rightCol + 1] = string.format("VEH=0x%08X LOCK=%d COLS=%d DOORS=%d PASS=%d",
                vMod, VEHICLE.GET_VEHICLE_DOOR_LOCK_STATUS(v), cols, doors, maxP)
            rightCol[#rightCol + 1] = string.format("HP: BODY=%.0f ENG=%.0f TANK=%.0f EST_MAX=%.1f", bHp, eHp, pHp, vMax)
            rightCol[#rightCol + 1] = string.format("FLAGS: WHL=%s SIR=%s AUD=%s DRV=%s ALM=%s TRF=%s LG=%d",
                bstr(VEHICLE.IS_VEHICLE_ON_ALL_WHEELS(v)), bstr(VEHICLE.IS_VEHICLE_SIREN_ON(v)),
                bstr(VEHICLE.IS_VEHICLE_SIREN_AUDIO_ON(v)), bstr(VEHICLE.IS_VEHICLE_DRIVEABLE(v, false, false)),
                bstr(VEHICLE.IS_VEHICLE_ALARM_ACTIVATED(v)), bstr(VEHICLE.IS_VEHICLE_STOPPED_AT_TRAFFIC_LIGHTS(v)), gear)
            rightCol[#rightCol + 1] = "DOORS: " .. doorStr
            rightCol[#rightCol + 1] = "WINDS: " .. winStr
        else
            rightCol[#rightCol + 1] = "VEH: NONE (ON FOOT) | IN_ANY=" .. bstr(PED.IS_PED_IN_ANY_VEHICLE(me, false, false, false))
            rightCol[#rightCol + 1] = "HP: BODY=0 ENG=0 TANK=0 EST_MAX=0.0"
            rightCol[#rightCol + 1] = "FLAGS: WHL=0 SIR=0 AUD=0 DRV=0 ALM=0 TRF=0 LG=0"
            rightCol[#rightCol + 1] = "DOORS: D0:- D1:- D2:- D3:- D4:- D5:-"
            rightCol[#rightCol + 1] = "WINDS: W0:- W1:- W2:- W3:- W4:- W5:-"
        end
        rightCol[#rightCol + 1] = "=== NEARBY VEHICLES RADAR ==="
        for i = 1, 6 do
            local nv = nearVehs[i]
            if nv then
                rightCol[#rightCol + 1] = string.format("V%d: %5.1fm M=0x%08X S=%.1f BHP=%.0f EHP=%.0f L=%d",
                    i, nv.d, nv.m, nv.spd, nv.bhp, nv.ehp, nv.lck)
            else
                rightCol[#rightCol + 1] = string.format("V%d: -- NO VEHICLE IN RANGE --", i)
            end
        end
        drawPanel(0.652, 0.014, 0.342, rightCol, 0x3DA5FFFF, 0xE6EEF8FF)
    end,
}
