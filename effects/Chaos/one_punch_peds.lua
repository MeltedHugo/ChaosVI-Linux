-- NPC melee hits kill in one punch using both native damage modifiers and melee hit enforcement.
local prevHp, touched = 0, {}

local function dist2(a, b)
    local dx, dy, dz = a.x - b.x, a.y - b.y, a.z - b.z
    return dx * dx + dy * dy + dz * dz
end

chaos.effect{
    name = "One-Punch Peds",
    category = "Peds",
    metaCategory = "Certainly Deadly",
    type = "short",
    desc = "NPC melee punches kill you in a single hit.",
    start = function()
        touched = {}
        PED.SET_AI_MELEE_WEAPON_DAMAGE_MODIFIER(100.0)
        local me = chaos.player()
        prevHp = me:exists() and ENTITY.GET_ENTITY_HEALTH(me) or 0
        if me:exists() then ENTITY.CLEAR_ENTITY_LAST_DAMAGE_ENTITY(me) end
    end,
    tick = function()
        PED.SET_AI_MELEE_WEAPON_DAMAGE_MODIFIER(100.0)
        local me = chaos.player()
        if chaos.inCutscene() or not me:exists() or PED.IS_PED_DEAD_OR_DYING(me, true) then
            prevHp = 0
            return
        end
        local mePos = chaos.coords(me)
        local nearby = chaos.nearbyPeds(25, 24)
        for _, p in ipairs(nearby) do
            if p ~= me and p:exists() and PED.IS_PED_HUMAN(p) then
                local k = tostring(p)
                if not touched[k] then
                    touched[k] = p
                    PED.SET_PED_TO_PLAYER_WEAPON_DAMAGE_MODIFIER(p, 100.0)
                end
            end
        end
        local hp = ENTITY.GET_ENTITY_HEALTH(me)
        if prevHp > 0 and hp < prevHp and not chaos.vehicle() then
            for _, p in ipairs(nearby) do
                if p ~= me and p:exists() and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false)
                    and ENTITY.HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(me, p, true, false) then
                    local meleeAttacker = PED.IS_PED_IN_MELEE_COMBAT(p) or PED.IS_PED_RUNNING_MELEE_TASK(p)
                        or (not WEAPON.IS_PED_ARMED(p, 4) and dist2(chaos.coords(p), mePos) <= 25.0)
                    if meleeAttacker then
                        PED.APPLY_DAMAGE_TO_PED(me, 1000, 0, p, false, 0)
                        ENTITY.SET_ENTITY_HEALTH(me, 0, p, true, false)
                        break
                    end
                end
            end
            if me:exists() then ENTITY.CLEAR_ENTITY_LAST_DAMAGE_ENTITY(me) end
        end
        prevHp = hp
    end,
    stop = function()
        PED.RESET_AI_MELEE_WEAPON_DAMAGE_MODIFIER()
        for _, p in pairs(touched) do
            if p:exists() then PED.SET_PED_TO_PLAYER_WEAPON_DAMAGE_MODIFIER(p, 1.0) end
        end
        touched, prevHp = {}, 0
    end,
}
