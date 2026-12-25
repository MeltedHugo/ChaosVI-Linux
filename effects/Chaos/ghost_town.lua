-- Zeroes ambient pedestrian, vehicle, and distant road population and clears ambient traffic and crowds.
local nextPurge = 0

local function suppressSpawns()
    PED.SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(0.0)
    PED.SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(0.0)
    PED._SET_AMBIENT_PED_DENSITY_MULTIPLIER_THIS_FRAME(0.0)
    VEHICLE.SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.0)
    VEHICLE.SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.0)
    VEHICLE.SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(0.0)
end

local function clearAmbient()
    if chaos.inCutscene() then return end
    local me = chaos.player()
    if not me:exists() then return end
    local myVeh = chaos.vehicle()
    local pedBudget, vehBudget = 160, 160

    for _, p in ipairs(chaos.allPeds(3000.0, 512)) do
        if pedBudget <= 0 then break end
        if p ~= me and p:exists() and PED.IS_PED_HUMAN(p)
            and not PED.IS_PED_A_PLAYER(p)
            and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p) then
            local v = PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) and PED.GET_VEHICLE_PED_IS_USING(p, false) or nil
            if not (myVeh and myVeh:exists() and v == myVeh) then
                chaos.remove(p)
                pedBudget = pedBudget - 1
            end
        end
    end

    for _, v in ipairs(chaos.allVehicles(3000.0, 512)) do
        if vehBudget <= 0 then break end
        if v ~= myVeh and v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) then
            local protect = false
            for seat = -1, 6 do
                local occ = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, seat)
                if occ and occ:exists() and (occ == me or PED.IS_PED_A_PLAYER(occ) or ENTITY.IS_ENTITY_A_MISSION_ENTITY(occ)) then
                    protect = true
                    break
                end
            end
            if not protect then
                for seat = -1, 6 do
                    local occ = VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, seat)
                    if occ and occ:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(occ) then
                        chaos.remove(occ)
                    end
                end
                chaos.remove(v)
                vehBudget = vehBudget - 1
            end
        end
    end
end

chaos.effect{
    name = "Ghost Town",
    category = "Peds",
    metaCategory = "Harmless",
    type = "long",
    desc = "Clears ambient pedestrians and traffic so the streets feel completely deserted.",
    start = function()
        nextPurge = 0
        POPULATION.DISABLE_AMBIENT_ROAD_POPULATION(true, true)
        suppressSpawns()
        clearAmbient()
    end,
    tick = function()
        suppressSpawns()
        local now = chaos.now()
        if now >= nextPurge then
            nextPurge = now + 0.15
            clearAmbient()
        end
    end,
    stop = function()
        POPULATION.ENABLE_AMBIENT_ROAD_POPULATION()
    end,
}
