-- Swaps you once to another free seat in your current vehicle without blocking you from switching back.
local function otherFreeSeats(v, me)
    local passengers, fallback = {}, {}
    for k = -1, VEHICLE.GET_VEHICLE_MAX_NUMBER_OF_PASSENGERS(v) - 1 do
        if VEHICLE.IS_VEHICLE_SEAT_FREE(v, k) and VEHICLE.GET_PED_IN_VEHICLE_SEAT(v, k) ~= me then
            if k >= 0 then passengers[#passengers + 1] = k else fallback[#fallback + 1] = k end
        end
    end
    return #passengers > 0 and passengers or fallback
end

chaos.effect{
    name = "Musical Chairs",
    category = "Vehicles",
    metaCategory = "Annoying",
    type = "instant",
    desc = "You swap to another free seat in your vehicle.",
    usable = function()
        local v = chaos.vehicle()
        return v ~= nil and #otherFreeSeats(v, chaos.player()) > 0
    end,
    start = function()
        local v = chaos.vehicle()
        if not v then return end
        local me = chaos.player()
        local seats = otherFreeSeats(v, me)
        if #seats > 0 then PED.SET_PED_INTO_VEHICLE(me, v, seats[math.random(#seats)]) end
    end,
}
