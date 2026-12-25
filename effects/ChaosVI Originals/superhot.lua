-- Full speed when you move or press movement/combat/driving controls, 0.15x slow motion when completely still.
local scale = 1.0
local moveInputs = {"INPUT_JUMP", "INPUT_SPRINT", "INPUT_AIM", "INPUT_ATTACK", "INPUT_VEH_ACCELERATE", "INPUT_VEH_BRAKE"}

local function acting()
    if math.abs(PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_LR")) > 0.15 then return true end
    if math.abs(PAD.GET_CONTROL_NORMAL(0, "INPUT_MOVE_UD")) > 0.15 then return true end
    if math.abs(PAD.GET_CONTROL_NORMAL(0, "INPUT_VEH_MOVE_LR")) > 0.15 then return true end
    for _, inp in ipairs(moveInputs) do
        if PAD.IS_CONTROL_PRESSED(0, inp) then return true end
    end
    return ENTITY.GET_ENTITY_SPEED(chaos.mover()) > 0.35
end

chaos.effect{
    name = "Superhot",
    category = "Time",
    metaCategory = "Harmless",
    type = "long",
    desc = "Time only moves when you move or act.",
    start = function() scale = 1.0 end,
    tick = function(dt)
        local active = acting()
        local want = active and 1.0 or 0.15
        local rate = active and 14.0 or 6.0
        scale = scale + (want - scale) * math.min(1.0, dt * rate)
        MISC.SET_TIME_SCALE(scale)
    end,
    stop = function() MISC.SET_TIME_SCALE(1.0) end,
}
