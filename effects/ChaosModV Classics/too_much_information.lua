-- Floods almost the entire screen with 120+ lines of live in-game telemetry (strictly game state, never OS/system data).
local nextScan, pedCount, vehCount, propCount = 0, 0, 0, 0
local nearPeds, nearVehs, nearProps = {}, {}, {}

local function distSq(a, b)
    local dx, dy, dz = a.x - b.x, a.y - b.y, a.z - b.z
    return dx * dx + dy * dy + dz * dz
end

local function bstr(v) return v and "1" or "0" end

local function drawPanel(x, y, w, lines, hdrColor, bodyColor)
    if #lines == 0 then return end
    local lh = 0.0208
    chaos.drawRect(x, y, w, 0.010 + #lines * lh, 0x060A10DF)
    for i, line in ipairs(lines) do
        local isHdr = line:sub(1, 3) == "==="
        chaos.drawText(line, x + 0.004, y + 0.005 + (i - 1) * lh, 0.0136, isHdr and hdrColor or bodyColor, 0)
    end
end

chaos.effect{
    name = "Too Much Information",
    category = "World",
    metaCategory = "Screen Effects",
    type = "short",
    desc = "Floods nearly the entire screen with live in-game telemetry.",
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
            nextScan = now + 0.35
            local peds = chaos.pedsWide(180, 140)
            local vehs = chaos.vehiclesWide(180, 140)
            local props = chaos.objects(75, 120)
            pedCount, vehCount, propCount = #peds, #vehs, #props
            nearPeds, nearVehs, nearProps = {}, {}, {}
            for i = 1, math.min(20, #peds) do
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
                        cmb = PED.IS_PED_IN_COMBAT(p, me),
                    }
                end
            end
            for i = 1, math.min(22, #vehs) do
                local q = vehs[i]
                if q and q:exists() then
                    local qc = chaos.coords(q)
                    nearVehs[#nearVehs + 1] = {
                        d = math.sqrt(distSq(pos, qc)),
                        m = ENTITY.GET_ENTITY_MODEL(q) or 0,
                        spd = ENTITY.GET_ENTITY_SPEED(q) or 0.0,
                        bhp = VEHICLE.GET_VEHICLE_BODY_HEALTH(q) or 0.0,
                        ehp = VEHICLE.GET_VEHICLE_ENGINE_HEALTH(q) or 0.0,
                        lck = VEHICLE.GET_VEHICLE_DOOR_LOCK_STATUS(q) or 0,
                        whl = VEHICLE.IS_VEHICLE_ON_ALL_WHEELS(q),
                        fire = FIRE.IS_ENTITY_ON_FIRE(q),
                    }
                end
            end
            for i = 1, math.min(18, #props) do
                local o = props[i]
                if o and o:exists() then
                    local oc = chaos.coords(o)
                    nearProps[#nearProps + 1] = {
                        d = math.sqrt(distSq(pos, oc)),
                        m = ENTITY.GET_ENTITY_MODEL(o) or 0,
                        x = oc.x, y = oc.y, z = oc.z,
                        att = ENTITY.IS_ENTITY_ATTACHED(o),
                        vatt = ENTITY.IS_ENTITY_ATTACHED_TO_ANY_VEHICLE(o),
                        vis = ENTITY.IS_ENTITY_VISIBLE(o),
                    }
                end
            end
        end

        local pid = PLAYER.GET_PLAYER_INDEX()
        local mover = chaos.mover()
        local mPos = chaos.coords(mover)
        local gz = chaos.groundZ(pos) or pos.z
        local approxZ = PATHFIND.GET_APPROX_FLOOR_FOR_POINT(pos.x, pos.y)
        local approxH = PATHFIND.GET_APPROX_HEIGHT_FOR_POINT(pos.x, pos.y)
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
        local wpDmg = PED.GET_PED_TO_PLAYER_WEAPON_DAMAGE_MODIFIER(me)
        local cmbMov = PED.GET_PED_COMBAT_MOVEMENT(me)
        local cmbRng = PED.GET_PED_COMBAT_RANGE(me)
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
        local lod = ENTITY.GET_ENTITY_LOD_DIST(me)
        local upVal = ENTITY.GET_ENTITY_UPRIGHT_VALUE(mover)
        local subLvl = ENTITY.GET_ENTITY_SUBMERGED_LEVEL(mover)
        local colInt = ENTITY._GET_COLLISION_INTENSITY(mover)
        local aglEnt = ENTITY.GET_ENTITY_HEIGHT_ABOVE_GROUND(mover, false)
        local pScript = ENTITY.GET_ENTITY_SCRIPT(me) or 0
        local voice = AUDIO._GET_LAST_PLAYED_SPEECH_FOR_PED(me) or 0
        local b0 = ENTITY.GET_WORLD_POSITION_OF_ENTITY_BONE(me, 0)
        local b1 = ENTITY.GET_WORLD_POSITION_OF_ENTITY_BONE(me, 1)
        local b2 = ENTITY.GET_WORLD_POSITION_OF_ENTITY_BONE(me, 2)
        local b3 = ENTITY.GET_WORLD_POSITION_OF_ENTITY_BONE(me, 3)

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
        local gpsOk = PATHFIND.GET_GPS_BLIP_ROUTE_FOUND()
        local gpsLen = PATHFIND.GET_GPS_BLIP_ROUTE_LENGTH()
        local navOk = PATHFIND.ARE_ALL_NAVMESH_REGIONS_LOADED()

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
        local invLook = PAD.IS_LOOK_INVERTED()
        local kbm = PAD.IS_USING_KEYBOARD_AND_MOUSE(0)

        local mvX = PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_LR")
        local mvY = PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_UD")
        local lkX = PAD.GET_CONTROL_NORMAL(0, "INPUT_LOOK_LR")
        local lkY = PAD.GET_CONTROL_NORMAL(0, "INPUT_LOOK_UD")
        local atk = PAD.GET_CONTROL_NORMAL(0, "INPUT_ATTACK")
        local atk2 = PAD.GET_CONTROL_NORMAL(0, "INPUT_ATTACK2")
        local aimIn = PAD.GET_CONTROL_NORMAL(0, "INPUT_AIM")
        local sprIn = PAD.GET_CONTROL_NORMAL(0, "INPUT_SPRINT")
        local jmpIn = PAD.GET_CONTROL_NORMAL(0, "INPUT_JUMP")
        local relIn = PAD.GET_CONTROL_NORMAL(0, "INPUT_RELOAD")
        local vAcc = PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_ACCELERATE")
        local vBrk = PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_BRAKE")
        local vLr = PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_MOVE_LR")
        local vHb = PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_HANDBRAKE")
        local vHrn = PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_HORN")
        local lBeh = PAD.GET_CONTROL_NORMAL(0, "INPUT_LOOK_BEHIND")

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
            "=== [1] PLAYER KINEMATICS & VITALS ===",
            string.format("POS=(%.3f, %.3f, %.3f) MVR=(%.2f, %.2f, %.2f)", pos.x, pos.y, pos.z, mPos.x, mPos.y, mPos.z),
            string.format("GND_Z=%.3f APRX_Z=%.2f APRX_H=%.2f AGL=%.2f/%2.2f", gz, approxZ, approxH, pos.z - gz, aglEnt),
            string.format("HDG=%.2f ROT=(%.3f, %.3f, %.3f) UP=%.2f", hdg, erot.x, erot.y, erot.z, upVal),
            string.format("FWD=(%.3f, %.3f, %.3f) SUBM=%.2f COL=%.2f", fw.x, fw.y, fw.z, subLvl, colInt),
            string.format("SPD=%.2f m/s | %.1f km/h | %.1f mph | FIRE=%s", spd, spd * 3.6, spd * 2.23694, bstr(FIRE.IS_ENTITY_ON_FIRE(mover))),
            string.format("BONE0=(%.1f,%.1f,%.1f) BONE1=(%.1f,%.1f,%.1f)", b0.x, b0.y, b0.z, b1.x, b1.y, b1.z),
            string.format("BONE2=(%.1f,%.1f,%.1f) BONE3=(%.1f,%.1f,%.1f)", b2.x, b2.y, b2.z, b3.x, b3.y, b3.z),
            string.format("HP=%d/%d | CLN=%d | AIDMG=%.1f | WPDMG=%.2f | LOD=%d A=%d", hp, maxHp, clean, aiDmg, wpDmg, lod, alpha),
            string.format("STAM=%.1f/%.1f (D=%.2f R=%.2f) SPEC=%.2f [%s/%s]", stam, maxStam, dMul, rMul, spAmt, bstr(spEn), bstr(spAct)),
            string.format("MODEL=0x%08X CHAR=0x%08X SCR=0x%08X", pModel, charHash or 0, pScript),
            string.format("POP=0x%X PRFS=0x%X CASH=$%d VOICE=0x%08X", popType or 0, proofs or 0, money or 0, voice),
            string.format("WANT=%d/%d* THR=%d | CMB_M=%d R=%d | ARR=%s GOD=%s",
                stars, maxStars, wThresh, cmbMov, cmbRng, bstr(arr), bstr(chaos.godMode())),
            string.format("LOCO: AIR=%s WAT=%s SUB=%s RAG=%s SPR=%s RUN=%s JMP=%s CLM=%s KO=%s TP=%s",
                bstr(air), bstr(wat), bstr(subm), bstr(rag), bstr(spr), bstr(run), bstr(jmp), bstr(clm), bstr(chaos.knockedOut()), bstr(chaos.teleporting())),
            "=== [2] WEAPONS, COMBAT & PAD BUS ===",
            string.format("HELD=0x%08X UNARM=0x%08X RDY=%s HST=%s", w, unarmed, bstr(wReady), bstr(holst)),
            string.format("ARM=%s AMMO_T=0x%08X AMMO=%d CLIP_M=%d", bstr(armed), aType, ammoTot, maxClip),
            string.format("CMB=%s MEL=%s ROL=%s REL=%s FIR=%s AIM=%s TRG=%s DRK=%s(%.1f)",
                bstr(comb), bstr(melee), bstr(roll), bstr(rel), bstr(shoot), bstr(fAim), bstr(targ), bstr(drunk), drunkLvl),
            string.format("IN_DEV: KBM=%s INV=%s MV=(%.2f,%.2f) LK=(%.2f,%.2f)", bstr(kbm), bstr(invLook), mvX, mvY, lkX, lkY),
            string.format("PAD_A: ATK=%.1f A2=%.1f AIM=%.1f SPR=%.1f JMP=%.1f REL=%.1f", atk, atk2, aimIn, sprIn, jmpIn, relIn),
            string.format("PAD_V: ACC=%.1f BRK=%.1f LR=%.2f HB=%.1f HRN=%.1f BEH=%.1f", vAcc, vBrk, vLr, vHb, vHrn, lBeh),
            "=== [3] NEARBY PEDS TELEMETRY (1..20) ===",
        }
        for i = 1, 20 do
            local np = nearPeds[i]
            if np then
                leftCol[#leftCol + 1] = string.format("P%02d:%5.1fm M=0x%08X HP=%3d/%3d S=%.1f A%sR%sC%s",
                    i, np.d, np.m, np.hp, np.mhp, np.spd, bstr(np.arm), bstr(np.rag), bstr(np.cmb))
            else
                leftCol[#leftCol + 1] = string.format("P%02d: -- NO PED --", i)
            end
        end
        drawPanel(0.004, 0.012, 0.328, leftCol, 0xFF4FA3FF, 0xB8F0D8FF)

        local topMid = {
            "=== [4] ENGINE, TIMERS, AUDIO & WORLD ===",
            string.format("FPS=%d DT=%.2fms FT=%.4f CNT=%d SCR_US=%.0f", fps, ms, fTime, fCnt, scrUs),
            string.format("TIMER=%d NS_TMR=%d UPTIME=%.2f ASP=%.3f TC=%d", gTimer, nsTimer, now, aspect, tcIdx),
            string.format("CLK %04d-%02d-%02d(W%d) %02d:%02d:%02d EP=%d", yr, mo, dy, dow, hr, mn, sc, epoch),
            string.format("ENV: RAIN=%.2f SNOW=%.2f WIND=%.2f NAV=%s WPT=%s", rain, snow, wind, bstr(navOk), HUD.IS_WAYPOINT_ACTIVE() and "1" or "0"),
            string.format("GPS=%s LEN=%d | RAD=%d GEN=%d UNL=%d MUS=%d", bstr(gpsOk), gpsLen, radIdx, radGen, radCnt, musMs),
            string.format("POOLS: PED=%d VEH=%d OBJ=%d | FADE=%s/%s BUSY=%s",
                pedCount, vehCount, propCount, CAM.IS_SCREEN_FADED_IN() and "IN" or "0", CAM.IS_SCREEN_FADED_OUT() and "OUT" or "0", bstr(HUD.BUSYSPINNER_IS_ON())),
            "=== [5] CAMERA MATRICES & FLAGS ===",
            string.format("FIN_C=(%.1f,%.1f,%.1f) GP_C=(%.1f,%.1f,%.1f)", camC.x, camC.y, camC.z, gpC.x, gpC.y, gpC.z),
            string.format("FIN_R=(%.2f,%.2f,%.2f) GP_R=(%.2f,%.2f,%.2f)", camR.x, camR.y, camR.z, gpR.x, gpR.y, gpR.z),
            string.format("FOV=%.2f GP_FOV=%.2f RH=%.1f RP=%.1f BEH=%s", fov, gpFov, relH, relP, bstr(cBeh)),
            string.format("CAM_FL: GP=%s AIM=%s FPA=%s CIN=%s SHK=%s HNT=%s", bstr(cGp), bstr(cAim), bstr(cFpAim), bstr(cCin), bstr(cShk), bstr(cHnt)),
            string.format("PLR_PLAY=%s DEAD=%s CAM_INTERP=%s", bstr(PLAYER.IS_PLAYER_PLAYING(pid)), bstr(PLAYER.IS_PLAYER_DEAD(pid)), bstr(CAM.IS_INTERPOLATING_TO_SCRIPT_CAMS())),
        }
        drawPanel(0.336, 0.012, 0.328, topMid, 0xFFD166FF, 0xDCE8F8FF)

        local botMid = {
            "=== [6] NEAREST WORLD PROPS & CARGO (1..18) ===",
        }
        for i = 1, 18 do
            local no = nearProps[i]
            if no then
                botMid[#botMid + 1] = string.format("O%02d:%5.1fm M=0x%08X ATT=%s/%s VIS=%s (%.0f,%.0f,%.0f)",
                    i, no.d, no.m, bstr(no.att), bstr(no.vatt), bstr(no.vis), no.x, no.y, no.z)
            else
                botMid[#botMid + 1] = string.format("O%02d: -- NO OBJECT --", i)
            end
        end
        drawPanel(0.336, 0.565, 0.328, botMid, 0xFFD166FF, 0xC8F0E8FF)

        local v = chaos.vehicle()
        local rightCol = {
            "=== [7] ACTIVE VEHICLE DIAGNOSTICS ===",
        }
        if v and v:exists() then
            local vMod = ENTITY.GET_ENTITY_MODEL(v) or 0
            local vRot = ENTITY.GET_ENTITY_ROTATION(v, 2)
            local vHdg = ENTITY.GET_ENTITY_HEADING(v)
            local bHp = VEHICLE.GET_VEHICLE_BODY_HEALTH(v)
            local eHp = VEHICLE.GET_VEHICLE_ENGINE_HEALTH(v)
            local pHp = VEHICLE.GET_VEHICLE_PETROL_TANK_HEALTH(v)
            local vMax = VEHICLE.GET_VEHICLE_ESTIMATED_MAX_SPEED(v)
            local doors = VEHICLE.GET_NUMBER_OF_VEHICLE_DOORS(v)
            local cols = VEHICLE.GET_NUMBER_OF_VEHICLE_COLOURS(v)
            local maxP = VEHICLE.GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v)
            local gear = VEHICLE.GET_LANDING_GEAR_STATE(v)
            local doorStr, lockStr = "", ""
            for di = 0, 5 do
                local st = VEHICLE._IS_VEHICLE_DOOR_BROKEN(v, di) and "X"
                    or (VEHICLE.IS_VEHICLE_DOOR_FULLY_OPEN(v, di) and "O" or "C")
                doorStr = doorStr .. string.format("D%d:%s ", di, st)
                lockStr = lockStr .. string.format("%d", VEHICLE.GET_VEHICLE_INDIVIDUAL_DOOR_LOCK_STATUS(v, di))
            end
            local winStr = ""
            for wi = 0, 5 do
                winStr = winStr .. string.format("W%d:%s ", wi, VEHICLE.IS_VEHICLE_WINDOW_INTACT(v, wi) and "1" or "0")
            end
            rightCol[#rightCol + 1] = string.format("VEH=0x%08X LOCK=%d DLK=%s COLS=%d PASS=%d",
                vMod, VEHICLE.GET_VEHICLE_DOOR_LOCK_STATUS(v), lockStr, cols, maxP)
            rightCol[#rightCol + 1] = string.format("HDG=%.1f ROT=(%.2f,%.2f,%.2f) DOORS=%d", vHdg, vRot.x, vRot.y, vRot.z, doors)
            rightCol[#rightCol + 1] = string.format("HP: BODY=%.0f ENG=%.0f TANK=%.0f MAX=%.1f m/s", bHp, eHp, pHp, vMax)
            rightCol[#rightCol + 1] = string.format("FLG: WHL=%s SIR=%s AUD=%s DRV=%s ALM=%s TRF=%s LG=%d",
                bstr(VEHICLE.IS_VEHICLE_ON_ALL_WHEELS(v)), bstr(VEHICLE.IS_VEHICLE_SIREN_ON(v)),
                bstr(VEHICLE.IS_VEHICLE_SIREN_AUDIO_ON(v)), bstr(VEHICLE.IS_VEHICLE_DRIVEABLE(v, false, false)),
                bstr(VEHICLE.IS_VEHICLE_ALARM_ACTIVATED(v)), bstr(VEHICLE.IS_VEHICLE_STOPPED_AT_TRAFFIC_LIGHTS(v)), gear)
            rightCol[#rightCol + 1] = string.format("UPS=%s UP=%.2f FIR=%s AGL=%.2f HALT=%s",
                bstr(ENTITY.IS_ENTITY_UPSIDEDOWN(v)), ENTITY.GET_ENTITY_UPRIGHT_VALUE(v), bstr(FIRE.IS_ENTITY_ON_FIRE(v)),
                ENTITY.GET_ENTITY_HEIGHT_ABOVE_GROUND(v, false), bstr(VEHICLE._IS_VEHICLE_BROUGHT_TO_HALT(v)))
            rightCol[#rightCol + 1] = "DOOR: " .. doorStr
            rightCol[#rightCol + 1] = "WIND: " .. winStr
        else
            rightCol[#rightCol + 1] = "VEH=NONE (ON FOOT) IN_ANY=" .. bstr(PED.IS_PED_IN_ANY_VEHICLE(me, false, false, false))
            rightCol[#rightCol + 1] = "HDG=0.0 ROT=(0.00,0.00,0.00) DOORS=0"
            rightCol[#rightCol + 1] = "HP: BODY=0 ENG=0 TANK=0 MAX=0.0 m/s"
            rightCol[#rightCol + 1] = "FLG: WHL=0 SIR=0 AUD=0 DRV=0 ALM=0 TRF=0 LG=0"
            rightCol[#rightCol + 1] = "UPS=0 UP=0.00 FIR=0 AGL=0.00 HALT=0"
            rightCol[#rightCol + 1] = "DOOR: D0:- D1:- D2:- D3:- D4:- D5:-"
            rightCol[#rightCol + 1] = "WIND: W0:- W1:- W2:- W3:- W4:- W5:-"
        end
        rightCol[#rightCol + 1] = "=== [8] NEARBY VEHICLES RADAR (1..22) ==="
        for i = 1, 22 do
            local nv = nearVehs[i]
            if nv then
                rightCol[#rightCol + 1] = string.format("V%02d:%5.1fm M=0x%08X S=%.1f B%.0f E%.0f L%d W%sF%s",
                    i, nv.d, nv.m, nv.spd, nv.bhp, nv.ehp, nv.lck, bstr(nv.whl), bstr(nv.fire))
            else
                rightCol[#rightCol + 1] = string.format("V%02d: -- NO VEHICLE --", i)
            end
        end
        rightCol[#rightCol + 1] = "=== [9] ACTIVE TELEMETRY BUS ==="
        rightCol[#rightCol + 1] = string.format("PLAYER_IDX=%d PED_PTR=0x%X MOV=0x%X TICK_DT=%.5fs", pid, me:exists() and 1 or 0, mover:exists() and 1 or 0, dt or 0.0)
        drawPanel(0.668, 0.012, 0.328, rightCol, 0x3DA5FFFF, 0xE6EEF8FF)
    end,
}
