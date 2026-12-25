-- Spawns Jason (when playing as Lucia) or Lucia (when playing as Jason) ~20 m ahead, dressed, hostile, with a launcher.
local launchers = {0x1FEF3CBD, 0x9A605B86, 0x7115D13A, 0xBC1A27DB, 0x86F4CC1D}
local enemyGroups = {"ARMY", "MERCENARY", "SECURITY_GUARD", "PRIVATE_SECURITY", "GANG_1", "COUGAR", "WILD_ANIMAL", "COP"}

local function pickPartnerModel(me)
    local cur = ENTITY.GET_ENTITY_MODEL(me)
    local jasonLow = chaos.modelKey("player_story000_01") & 0xFFFFFFFF
    local luciaLow = chaos.modelKey("player_story000_00") & 0xFFFFFFFF
    if cur == jasonLow then return "player_story000_00" end
    if cur == luciaLow then return "player_story000_01" end
    return PED.IS_PED_MALE(me) and "player_story000_00" or "player_story000_01"
end

local function camForwardAngle(me)
    local r = CAM.GET_FINAL_RENDERED_CAM_ROT(2)
    local deg = math.abs(r.x) > 6.4 or math.abs(r.y) > 6.4 or math.abs(r.z) > 6.4
    local rz = r.z * (deg and (math.pi / 180.0) or 1.0)
    if r then return rz + math.pi * 0.5 end
    return math.rad((ENTITY.GET_ENTITY_HEADING(me) + 90.0) % 360.0)
end

local function findSpawnSpot(me, c)
    local baseYaw = camForwardAngle(me)
    local offsets = {0.0, 0.35, -0.35, 0.7, -0.7, 1.2, -1.2, math.pi}
    for _, dist in ipairs({20.0, 15.0, 11.0}) do
        for _, off in ipairs(offsets) do
            local a = baseYaw + off
            local x, y = c.x + math.cos(a) * dist, c.y + math.sin(a) * dist
            local gz = chaos.groundZ(chaos.vec(x, y, c.z + 25.0))
            if gz and not chaos.probe(chaos.vec(c.x, c.y, c.z + 1.0), chaos.vec(x, y, gz + 1.0), me) then
                local face = (math.deg(math.atan(-(c.x - x), c.y - y)) + 360.0) % 360.0
                return chaos.vec(x, y, gz + 0.5), face
            end
        end
    end
    local x, y = c.x + math.cos(baseYaw) * 18.0, c.y + math.sin(baseYaw) * 18.0
    local gz = chaos.groundZ(chaos.vec(x, y, c.z + 25.0))
    return chaos.vec(x, y, (gz or c.z) + 0.5), (math.deg(math.atan(-(c.x - x), c.y - y)) + 360.0) % 360.0
end

local function setHostileGroup(p, me)
    local myGrp = PED.GET_PED_RELATIONSHIP_GROUP_HASH(me)
    local origGrp = PED.GET_PED_RELATIONSHIP_GROUP_HASH(p)
    local chosenGrp = origGrp
    for _, gname in ipairs(enemyGroups) do
        local gh = chaos.joaat(gname)
        PED.SET_PED_RELATIONSHIP_GROUP_HASH(p, gh)
        local cur = PED.GET_PED_RELATIONSHIP_GROUP_HASH(p)
        if cur ~= origGrp and cur ~= myGrp then
            chosenGrp = cur
            break
        end
    end
    PED.SET_RELATIONSHIP_BETWEEN_GROUPS(5, chosenGrp, myGrp)
    PED.SET_RELATIONSHIP_BETWEEN_GROUPS(5, myGrp, chosenGrp)
    return origGrp, chosenGrp
end

local function engage(p, me)
    if not p:exists() or not me:exists() then return end
    setHostileGroup(p, me)
    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(p, true)
    PED.SET_PED_KEEP_TASK(p, true)
    PED.SET_PED_COMBAT_ABILITY(p, 2)
    PED.SET_PED_COMBAT_RANGE(p, 2)
    PED.SET_PED_COMBAT_MOVEMENT(p, 2)
    PED.SET_PED_ACCURACY(p, 75)
    PED.SET_PED_FIRING_PATTERN(p, chaos.joaat("FIRING_PATTERN_FULL_AUTO"))
    for _, id in ipairs({5, 7, 16, 17, 23, 43, 46}) do
        PED.SET_PED_COMBAT_ATTRIBUTES(p, id, true)
    end
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 0, false)
    PED.SET_PED_COMBAT_ATTRIBUTES(p, 8, false)
    PED.REGISTER_TARGET(p, me, true)
    TASK.TASK_COMBAT_PED(p, me, 0, 0, 0, 0)
end

chaos.effect{
    name = "Lovers to Enemies",
    category = "Peds",
    metaCategory = "Certainly Deadly",
    type = "instant",
    desc = "Your partner spawns 20 m away armed with a rocket launcher and tries to kill you.",
    start = function()
        chaos.run(function()
            local me = chaos.player()
            if not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) or CAM.IS_SCREEN_FADED_OUT() then return end
            local partner = pickPartnerModel(me)
            local mc = chaos.coords(me)
            local pos, heading = findSpawnSpot(me, mc)
            local p = chaos.spawnPed(partner, pos, heading)
            if not p or not p:exists() then
                chaos.log("Lovers to Enemies: failed to spawn " .. partner)
                return
            end

            local dressed = chaos.dressDefault(p)
            if not p:exists() then return end
            ENTITY.SET_ENTITY_VISIBLE(p, true)
            ENTITY.SET_ENTITY_INVINCIBLE(p, false)
            ENTITY.SET_ENTITY_CAN_BE_DAMAGED(p, true)

            local gave = 0
            for _, h in ipairs(launchers) do
                if chaos.giveWeapon(p, h) then
                    gave = h
                    WEAPON.SET_CURRENT_PED_WEAPON(p, h, true, 0, false, false, 0)
                    break
                end
            end

            local origGrp, chosenGrp = setHostileGroup(p, me)
            engage(p, me)
            chaos.wait(300)
            if p:exists() and me:exists() and not PED.IS_PED_DEAD_OR_DYING(p, true) then
                if gave ~= 0 then WEAPON.SET_CURRENT_PED_WEAPON(p, gave, true, 0, false, false, 0) end
                engage(p, me)
                local pc = chaos.coords(p)
                local d = math.sqrt((pc.x - mc.x)^2 + (pc.y - mc.y)^2 + (pc.z - mc.z)^2)
                chaos.log(string.format(
                    "Lovers to Enemies: %s dressed=%s wep=0x%08X grp=0x%08X->0x%08X rel=%d combat=%s dist=%.1f hp=%d",
                    partner, tostring(dressed), gave, origGrp or 0, chosenGrp or 0,
                    PED.GET_RELATIONSHIP_BETWEEN_PEDS(p, me) or -1,
                    tostring(PED.IS_PED_IN_COMBAT(p, me)), d, ENTITY.GET_ENTITY_HEALTH(p) or -1))
            end
            if p:exists() then chaos.release(p) end
        end)
    end,
}
