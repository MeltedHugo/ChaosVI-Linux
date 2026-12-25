-- Holds the handbrake once you start rolling (above 3.5 m/s) so you can still launch from a stop, then slide uncontrollably.
local lastVeh, locked = nil, false

local function release(v)
    if v and v:exists() then VEHICLE.SET_VEHICLE_HANDBRAKE(v, false) end
end

chaos.effect{
    name = "Stuck Handbrake",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "short",
    desc = "Your vehicle's handbrake jams on once you start moving.",
    usable = function() return chaos.vehicle() ~= nil end,
    start = function() lastVeh, locked = nil, false end,
    tick = function()
        local v = chaos.vehicle()
        if lastVeh and lastVeh ~= v then
            release(lastVeh)
            locked = false
        end
        lastVeh = v
        if not v or not v:exists() then return end
        local speed = ENTITY.GET_ENTITY_SPEED(v)
        if not locked and speed > 3.5 then locked = true
        elseif locked and speed < 2.2 then locked = false end
        if locked then
            VEHICLE.SET_VEHICLE_HANDBRAKE(v, true)
            PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_VEH_HANDBRAKE", 1.0)
        else
            VEHICLE.SET_VEHICLE_HANDBRAKE(v, false)
        end
    end,
    stop = function()
        release(lastVeh)
        release(chaos.vehicle())
        lastVeh, locked = nil, false
    end,
}
