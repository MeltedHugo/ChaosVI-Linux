-- NPCs and police completely ignore you while active; restored cleanly in stop.
local function setIgnore(on)
    local me = chaos.player()
    if not me:exists() then return end
    PLAYER.SET_EVERYONE_IGNORE_PLAYER(me, on)
    PLAYER.SET_POLICE_IGNORE_PLAYER(me, on)
end

chaos.effect{
    name = "Ignored by Everyone",
    category = "Peds",
    type = "long",
    desc = "NPCs and police act like you aren't even there.",
    start = function() setIgnore(true) end,
    tick = function() setIgnore(true) end,
    stop = function() setIgnore(false) end,
}
