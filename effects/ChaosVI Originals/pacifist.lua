-- Five times a second, everyone within 80 m (up to 48) is checked: hurt by you, or by your vehicle, since it started.
-- Anyone already hurt when first seen doesn't count. The first one sets you on fire, and 2.5 s later you die. It kills
-- you only once: after that it's over for this run (you came back to life still marked, and burned again and again).
local seen, nextCheck, fired, burnAt, done

local function hurtByMe(p, me, mine)
    return ENTITY.HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(p, me, true, true)
        or (mine ~= nil and mine:exists() and ENTITY.HAS_ENTITY_BEEN_DAMAGED_BY_ENTITY(p, mine, true, true))
end

chaos.effect{
    name = "Pacifist",
    category = "Player",
    metaCategory = "Probably Deadly",
    type = "long",
    desc = "Hurt anyone, or any animal, and you burn to death. Shoot all you like: just don't hit anything alive.",
    start = function() seen, nextCheck, fired, burnAt, done = {}, 0, false, 0, false end,
    tick = function(dt)
        local me = chaos.player()
        if done or not me:exists() then return end
        if chaos.inCutscene() then
            if FIRE.IS_ENTITY_ON_FIRE(me) then FIRE.STOP_ENTITY_FIRE(me, false, false) end
            if fired then burnAt = burnAt + (dt or 0) end
            return
        end
        if fired then
            if PED.IS_PED_DEAD_OR_DYING(me, true) then
                done = true
                FIRE.STOP_ENTITY_FIRE(me, false, false)
                return
            end
            if not FIRE.IS_ENTITY_ON_FIRE(me) then FIRE.START_ENTITY_FIRE(me, 0, 0, 0) end
            if chaos.now() - burnAt > 2.5 then
                if not chaos.godMode() then ENTITY.SET_ENTITY_INVINCIBLE(me, false) end
                ENTITY.SET_ENTITY_HEALTH(me, 0, nil, false, false)
                done = true
                chaos.log("Pacifist: killed you once; over for this run")
            end
            return
        end
        if chaos.now() < nextCheck then return end
        nextCheck = chaos.now() + 0.2
        local mine = chaos.vehicle()
        for _, p in ipairs(chaos.nearbyPeds(80, 48)) do
            if p ~= me and p:exists() then
                local key = tostring(p)
                local hurt = hurtByMe(p, me, mine)
                if seen[key] == nil then
                    seen[key] = hurt
                elseif hurt and not seen[key] then
                    fired, burnAt = true, chaos.now()
                    FIRE.START_ENTITY_FIRE(me, 0, 0, 0)
                    chaos.notify("Pacifist! You hurt someone...")
                    chaos.log(PED.IS_PED_HUMAN(p) and "Pacifist: you hurt someone: you burn" or "Pacifist: you hurt an animal: you burn")
                    return
                end
            end
        end
    end,
}
