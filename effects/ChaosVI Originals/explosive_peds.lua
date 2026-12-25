-- Everyone within 70 m (up to 48) is read on first sight (health, down, ragdoll), ten times a second, and blows up on a
-- change from that: a hit by a car, a punch, a fall, a shot. At most 4 a tick; each only once.
local seen, boomed, nextCheck = {}, {}, 0

chaos.effect{
    name = "Explosive Peds",
    category = "Peds",
    metaCategory = "Probably Deadly",
    type = "short",
    desc = "Anyone near you who gets hurt, knocked over or killed blows up.",
    start = function() seen, boomed, nextCheck = {}, {}, 0 end,
    tick = function()
        if chaos.now() < nextCheck then return end
        nextCheck = chaos.now() + 0.1
        local booms = 0
        local next = {}
        local me = chaos.player()
        for _, p in ipairs(chaos.nearbyPeds(70, 48)) do
            local key = tostring(p)
            if p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p) and not boomed[key] then
                local hp = ENTITY.GET_ENTITY_HEALTH(p)
                local down, rag = PED.IS_PED_DEAD_OR_DYING(p, true), PED.IS_PED_RAGDOLL(p)
                local was = seen[key]
                if was and booms < 4 and ((down and not was.down) or (rag and not was.rag) or hp < was.hp - 5) then
                    FIRE.ADD_EXPLOSION(chaos.coords(p), 0, 1.0, true, false, 0.4)
                    boomed[key] = true
                    booms = booms + 1
                else
                    next[key] = {hp = hp, down = down, rag = rag}
                end
            end
        end
        seen = next
    end,
    stop = function() seen, boomed = {}, {} end,
}
