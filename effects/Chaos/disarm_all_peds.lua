-- Forces nearby NPCs (including drivers) to drop their held weapons, clears ammo, and switches to unarmed.
local function stripPed(p)
    if not p or not p:exists() or PED.IS_PED_A_PLAYER(p) or ENTITY.IS_ENTITY_A_MISSION_ENTITY(p) then return end
    if WEAPON.IS_PED_ARMED(p, 7) then
        WEAPON.MAKE_PED_DROP_WEAPON(p, false, 0, false, false)
    end
    WEAPON._REMOVE_ALL_PED_AMMO(p)
    local unarmed = WEAPON._GET_DEFAULT_UNARMED_WEAPON_HASH(p)
    if unarmed and unarmed ~= 0 then
        WEAPON.SET_CURRENT_PED_WEAPON(p, unarmed, true, 0, false, false, 0)
    end
end

chaos.effect{
    name = "Disarm All Peds",
    category = "Peds",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Every NPC around you drops their weapons and ammo.",
    start = function()
        local me = chaos.player()
        for _, v in ipairs(chaos.vehiclesWide(90, 40)) do
            if v:exists() then
                for seat = -1, 4 do
                    local d = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, seat)
                    if d and d ~= me then stripPed(d) end
                end
            end
        end
        for _, p in ipairs(chaos.pedsWide(100, 70)) do
            if p ~= me then stripPed(p) end
        end
    end,
}
