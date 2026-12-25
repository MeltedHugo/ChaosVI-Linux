-- People on foot within 150 m (not mission people) fill your vehicle's free seats. They ignore what goes on around them
-- and won't flee, fight or get out; anyone who does get out is put back. Once you leave the vehicle they're let go.
local LEAVE_VEHICLES = 75

local function freeSeats(v)
    local n = 0
    for seat = 0, VEHICLE.GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v) - 1 do
        if VEHICLE.IS_VEHICLE_SEAT_FREE(v, seat) then n = n + 1 end
    end
    return n
end

chaos.effect{
    name = "Surprise Passengers",
    category = "Peds",
    metaCategory = "Annoying",
    type = "instant",
    desc = "People nearby are suddenly sitting in your vehicle's free seats.",
    start = function()
        local v = chaos.vehicle()
        if not v then return end
        local me = chaos.player()
        local pool = {}
        for _, p in ipairs(chaos.pedsWide(150, 60)) do
            if p:exists() and p ~= me and not ENTITY.IS_ENTITY_A_MISSION_ENTITY(p) and PED.IS_PED_HUMAN(p)
                and not PED.IS_PED_DEAD_OR_DYING(p, true) and not PED.IS_PED_IN_ANY_VEHICLE(p, false, false, false) then
                pool[#pool + 1] = p
            end
        end
        local free = freeSeats(v)
        local riders = {}
        for seat = 0, VEHICLE.GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v) - 1 do
            if #pool == 0 then break end
            if VEHICLE.IS_VEHICLE_SEAT_FREE(v, seat) then
                local r = table.remove(pool, math.random(#pool))
                PED.SET_PED_INTO_VEHICLE(r, v, seat)
                PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(r, true)
                PED.SET_PED_FLEE_ATTRIBUTES(r, 0, false)
                PED.SET_PED_COMBAT_ATTRIBUTES(r, LEAVE_VEHICLES, false)
                PED.SET_PED_KEEP_TASK(r, true)
                riders[#riders + 1] = {p = r, seat = seat}
            end
        end
        chaos.log("Surprise Passengers: " .. #riders .. " seated (of " .. free .. " free seats)")
        -- twice a second: riders stay in their seats while you're in the vehicle; once you're out they're let go
        while #riders > 0 do
            chaos.wait(500)
            local inside = v:exists() and PED.IS_PED_IN_VEHICLE(me, v, false, false, false)
            for i = #riders, 1, -1 do
                local r = riders[i]
                local done = not r.p:exists() or not v:exists() or PED.IS_PED_DEAD_OR_DYING(r.p, true)
                if not done and not inside then
                    PED.SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(r.p, false)
                    PED.SET_PED_KEEP_TASK(r.p, false)
                    TASK.CLEAR_PED_TASKS(r.p, false, false)
                    done = true
                elseif not done and not PED.IS_PED_IN_VEHICLE(r.p, v, false, false, false) and VEHICLE.IS_VEHICLE_SEAT_FREE(v, r.seat) then
                    PED.SET_PED_INTO_VEHICLE(r.p, v, r.seat)  -- got out: back in
                end
                if done then table.remove(riders, i) end
            end
        end
    end,
}
