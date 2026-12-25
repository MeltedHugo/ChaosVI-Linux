-- Kills all nearby police / tactical peds immediately.
local copHash = chaos.joaat("COP")
local copModels = {
    "s_m_x_bv_policeambient_00", "s_m_x_ca_policeambient_00", "ie_copsc_m_00", "ie_copsc_m_02",
    "s_m_x_ca_tacticalheavy_00", "s_m_x_ca_tacticallight_00", "s_m_x_bv_tacticallight_00",
}

local function isCop(p)
    if PED.GET_PED_RELATIONSHIP_GROUP_HASH(p) == copHash then return true end
    for _, m in ipairs(copModels) do
        if PED.IS_PED_MODEL(p, chaos.joaat(m)) then return true end
    end
    return false
end

chaos.effect{
    name = "Kill All Cops",
    category = "Peds",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Every nearby police officer drops dead.",
    start = function()
        local me = chaos.player()
        for _, p in ipairs(chaos.pedsWide(150, 80)) do
            if p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p)
                and not PED.IS_PED_DEAD_OR_DYING(p, true) and isCop(p) then
                ENTITY.SET_ENTITY_HEALTH(p, 0, nil, false, false)
            end
        end
    end,
}
