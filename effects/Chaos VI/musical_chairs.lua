-- Moves you to a random free passenger seat and keeps you from sliding straight back into the driver's seat.
local targetSeat, targetVeh = nil, nil

local function freePassengerSeats(v)
    local free = {}
    for k = 0, VEHICLE.GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v) - 1 do
        if VEHICLE.IS_VEHICLE_SEAT_FREE(v, k) then free[#free + 1] = k end
    end
    return free
end

chaos.effect{
    name = "Musical Chairs",
    category = "Vehicles",
    type = "short",
    desc = "You swap to a passenger seat and can't shuffle back to drive until it runs out (you can still exit).",
    usable = function()
        local v = chaos.vehicle()
        return v ~= nil and #freePassengerSeats(v) > 0
    end,
    start = function()
        targetSeat, targetVeh = nil, nil
        local v = chaos.vehicle()
        if not v then return end
        local free = freePassengerSeats(v)
        if #free == 0 then return end
        targetSeat = free[math.random(#free)]
        targetVeh = v
        PED.SET_PED_INTO_VEHICLE(chaos.player(), v, targetSeat)
    end,
    tick = function()
        local v = chaos.vehicle()
        if not v or not targetSeat or v ~= targetVeh then return end
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_VEH_SHUFFLE", true)
        local me = chaos.player()
        if VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, -1) == me and VEHICLE.IS_VEHICLE_SEAT_FREE(v, targetSeat) then
            PED.SET_PED_INTO_VEHICLE(me, v, targetSeat)
        end
    end,
    stop = function() targetSeat, targetVeh = nil, nil end,
}
