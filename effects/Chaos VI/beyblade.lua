-- Every vehicle within 400 m (up to 150), boats too, not yours and none you're in: the list is read twice a second and
-- each one is spun every frame.
local spinning, nextScan = {}, 0

chaos.effect{
    name = "Beyblade",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "Every vehicle within 400 m spins like a top, boats too: parked ones and NPCs', not yours.",
    start = function() spinning, nextScan = {}, 0 end,
    tick = function()
        if chaos.now() >= nextScan then
            nextScan = chaos.now() + 0.5
            spinning = chaos.vehiclesWide(400, 150)
        end
        local me = chaos.player()
        local spin = chaos.vec(0, 0, 8)
        for _, v in ipairs(spinning) do
            if v:exists() and not PED.IS_PED_IN_VEHICLE(me, v, false, false, false) then ENTITY.SET_ENTITY_ANGULAR_VELOCITY(v, spin) end
        end
    end,
}
