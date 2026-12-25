-- Moderate camera jolts every 0.25-0.40 s; nearby peds stumble/ragdoll and vehicles (yours too) hop.
local strength, radius = 8, 70
local nextCam, nextShake = 0, 0

local function rand(a, b) return a + math.random() * (b - a) end
local function dist(a, b) return math.sqrt((a.x - b.x) ^ 2 + (a.y - b.y) ^ 2 + (a.z - b.z) ^ 2) end

chaos.effect{
    name = "Earthquake",
    category = "World",
    metaCategory = "Difficult",
    type = "short",
    desc = "The ground shakes: camera jolts, cars bounce, people stumble.",
    start = function() nextCam, nextShake = 0, 0 end,
    tick = function()
        local now = chaos.now()
        local inCut = chaos.inCutscene()
        if not inCut and now >= nextCam then
            nextCam = now + 0.25 + math.random(0, 15) / 100
            CAM.SHAKE_GAMEPLAY_CAM(chaos.joaat("JOLT_SHAKE"), 0.55)
        end
        if now < nextShake then return end
        nextShake = now + 0.15 + math.random(0, 10) / 100
        local c = chaos.coords()
        local me = chaos.player()
        for _, p in ipairs(chaos.nearbyPeds(radius, 30)) do
            if p ~= me and p:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p) and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then
                local k = strength * (1 - 0.5 * dist(chaos.coords(p), c) / radius)
                if math.random(0, 99) < math.floor(k * 3) then
                    PED.SET_PED_CAN_RAGDOLL(p, true)
                    chaos.push(p, rand(-k, k) * 0.6, rand(-k, k) * 0.6, k * 0.65)
                end
            end
        end
        local mine = chaos.vehicle()
        for _, v in ipairs(chaos.nearbyVehicles(radius, 24)) do
            if v ~= mine and v:exists() and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(v) and math.random(0, 1) == 0 then
                chaos.push(v, rand(-2.5, 2.5), rand(-2.5, 2.5), rand(2.0, 4.5))
            end
        end
        if not inCut and mine and mine:exists() then
            chaos.push(mine, rand(-1.5, 1.5), rand(-1.5, 1.5), rand(1.0, 2.5))
        end
    end,
    stop = function() CAM.STOP_GAMEPLAY_CAM_SHAKING(true) end,
}
