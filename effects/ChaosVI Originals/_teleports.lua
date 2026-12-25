-- Shared by the Chaos VI pack's teleport effects. Files load in name order, so this one comes first; it puts its
-- helpers in the ChaosVI table, which the teleport files use. (Your own pack can't count on this file: copy what you
-- need into your pack instead.)
ChaosVI = ChaosVI or {}

-- Places. x and y from Kerosene's locations.txt ("Landmarks Data", CC BY 4.0, gtadb.org and contributors),
-- the ground found there. A z is a saved spot (where you stood, feet 1 m lower) and a heading in radians.
ChaosVI.places = {
    {key = "prison", effect = "Teleport to Leonida State Prison", name = "Leonida State Prison", x = -5061.067, y = 1774.048, z = 30.080, heading = 1.3712},
    {key = "airbase", effect = "Teleport to Mile Zero Air Station", name = "Mile Zero Air Station", x = -6956.5, y = -6402.9},
    {key = "wildhog", effect = "Teleport to Wild Hog Point", name = "Wild Hog Point", x = -7507.229, y = 3263.272, z = 36.856, heading = 0.3561},
    {key = "swamp", effect = "Teleport to Buckskin Swamp", name = "Buckskin Swamp", x = -3845.4, y = 1432.1},
    {key = "dam", effect = "Teleport to Dawson Dam", name = "Dawson Dam", x = -2868.944, y = 6826.856, z = 118.375, heading = 4.0691},
    {key = "stadium", effect = "Teleport to Allied Crystal Stadium", name = "Allied Crystal Stadium", x = -2735.3, y = 4693.6},
    {key = "power", effect = "Teleport to Tortoise Head Power Station", name = "Tortoise Head Power Station", x = -1585.224, y = -3697.021, z = 6.789, heading = 1.6508},
    {key = "lighthouse", effect = "Teleport to the Lighthouse", name = "the Lighthouse (Lummox County)", x = -3988.3, y = 8616.2},
}
ChaosVI.placeByKey = {}
for _, p in ipairs(ChaosVI.places) do ChaosVI.placeByKey[p.key] = p end

-- A fake teleport holds the other teleports off between its moves (a time, so it runs out if Clean Up Chaos stops it).
ChaosVI.holdUntil = 0
function ChaosVI.canTeleport() return chaos.canTeleport() and chaos.now() >= ChaosVI.holdUntil end

-- Starts the landing at a place; true if it started.
function ChaosVI.go(place)
    return chaos.teleport(chaos.vec(place.x, place.y, place.z or 0), {heading = place.heading, name = place.name})
end

-- Waits until the landing is done.
function ChaosVI.landed(onStep)
    while chaos.teleporting() do
        if onStep then onStep() end
        chaos.wait(50)
    end
    if onStep then onStep() end
end

-- A spot at a random angle and distance from you, on the ground the game reports there (asked from a little above your
-- height, so a roof high over you isn't it); no ground, or ground far above or below you: another spot, 6 tries.
-- Your vehicle comes with you.
function ChaosVI.hop(minR, maxR)
    if not chaos.canTeleport() then return false end
    local e = chaos.mover()
    if not e:exists() then return false end
    local c = chaos.coords(e)
    for _ = 1, 6 do
        local a = math.random() * 2 * math.pi
        local r = minR + math.random() * (maxR - minR)
        local x, y = c.x + math.cos(a) * r, c.y + math.sin(a) * r
        local g = chaos.groundZ(chaos.vec(x, y, c.z + math.max(3, r * 0.5)))
        if g and math.abs(g - c.z) <= 25 then
            ENTITY.SET_ENTITY_COORDS_NO_OFFSET(e, chaos.vec(x, y, g + chaos.groundOffset(e)), false, false, false, -1.0)
            return true
        end
    end
    return false
end

-- The fakes: the list shows a real teleport and you go there; a few seconds later you're back where you were, and the
-- list shows the fake. With n fakes there are n + 1 moves: there, back, there, back... An odd n ends back where you
-- were, an even n ends there for real. Each time, the list shows the fake so far.
local fakeNames = {"Fake Teleport", "Fake Fake Teleport", "Fake Fake Fake Teleport", "Fake Fake Fake Fake Teleport"}
function ChaosVI.fake(depth)
    local place = ChaosVI.places[math.random(#ChaosVI.places)]
    chaos.showAs(place.effect)  -- before any wait
    local e = chaos.mover()
    if not e:exists() then return end
    local from = chaos.coords(e)
    local heading = ENTITY.GET_ENTITY_HEADING(e)

    -- Odd-depth fakes ("Fake Teleport" and "Fake Fake Fake Teleport") bring the player back: lock wanted level to
    -- whatever was active before teleporting so restricted areas (prison, air station) don't add stars mid-fake.
    local lockPolice = (depth % 2 == 1)
    local me = chaos.player()
    local lockedLevel = (lockPolice and me:exists()) and PLAYER.GET_PLAYER_WANTED_LEVEL(me) or nil
    local prevMax = lockPolice and PLAYER.GET_MAX_WANTED_LEVEL() or nil
    local function clampPolice()
        if not lockedLevel then return end
        local p = chaos.player()
        if not p:exists() then return end
        PLAYER.SET_MAX_WANTED_LEVEL(lockedLevel)
        local cur = PLAYER.GET_PLAYER_WANTED_LEVEL(p)
        if cur > lockedLevel then
            PLAYER.CLEAR_PLAYER_WANTED_LEVEL(p)
            if lockedLevel > 0 then PLAYER.VI_RAISE_PLAYER_WANTED_LEVEL(p, lockedLevel) end
        end
    end
    local restored = false
    local function restorePolice()
        if restored then return end
        restored = true
        ChaosVI.holdUntil = 0
        if lockedLevel and prevMax then
            clampPolice()
            PLAYER.SET_MAX_WANTED_LEVEL(prevMax)
        end
    end
    local _policeGuard <close> = setmetatable({}, {__close = restorePolice})

    if lockPolice then clampPolice() end
    for move = 0, depth do
        if move > 0 then
            local gap = move == 1 and 4 + math.random() * 2 or 2.5 + math.random() * 1.5
            local untilT = chaos.now() + gap
            ChaosVI.holdUntil = untilT + 15
            while chaos.now() < untilT do
                if lockPolice then clampPolice() end
                chaos.wait(50)
            end
        end
        local started
        if move % 2 == 0 then
            started = ChaosVI.go(place)
        else
            started = chaos.teleport(from, {heading = heading, mode = "exact"})
        end
        if not started then
            restorePolice()
            return
        end
        ChaosVI.landed(lockPolice and clampPolice or nil)
        if move >= 1 then chaos.reveal(fakeNames[math.min(move, 4)]) end
    end
    if lockPolice then
        -- Hold lock briefly after returning so streaming out of a restricted area doesn't add late stars.
        for _ = 1, 4 do
            clampPolice()
            chaos.wait(50)
        end
    end
    restorePolice()
    chaos.log(fakeNames[depth] .. ": done (" .. (depth % 2 == 1 and "back where you were" or "there for real") .. ")")
end
