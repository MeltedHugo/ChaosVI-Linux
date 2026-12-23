local function freeSeats(v)
    local free = {}
    for k = -1, VEHICLE.GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v) - 1 do
        if VEHICLE.IS_VEHICLE_SEAT_FREE(v, k) then free[#free + 1] = k end
    end
    return free
end

chaos.effect{
    name = "Musical Chairs",
    category = "Vehicles",
    type = "instant",
    desc = "You swap to a random free seat in your vehicle.",
    start = function()
        local v = chaos.vehicle()
        if not v then return end
        local free = freeSeats(v)
        if #free > 0 then PED.SET_PED_INTO_VEHICLE(chaos.player(), v, free[math.random(#free)]) end
    end,
}
