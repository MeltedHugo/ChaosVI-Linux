-- Shooting pushes you (or your vehicle) backward with heavy kickback.
local nextPush = 0

chaos.effect{
    name = "Recoil Chaos",
    category = "Player",
    metaCategory = "Difficult",
    type = "short",
    desc = "Every shot kicks you hard backward.",
    start = function() nextPush = 0 end,
    tick = function()
        local me = chaos.player()
        if not me:exists() or not PED.IS_PED_SHOOTING(me) then return end
        local now = chaos.now()
        if now < nextPush then return end
        nextPush = now + 0.08
        local m = chaos.mover()
        local fw = ENTITY.GET_ENTITY_FORWARD_VECTOR(m)
        local k = chaos.vehicle() and 12.0 or 8.5
        chaos.push(m, -fw.x * k, -fw.y * k, chaos.vehicle() and 1.2 or 2.4)
    end,
}
