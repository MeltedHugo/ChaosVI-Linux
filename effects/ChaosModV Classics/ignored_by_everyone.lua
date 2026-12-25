-- Everyone ignores you and wanted level stays suppressed safely (avoids inferred-medium SET_POLICE_IGNORE_PLAYER).
local function setIgnore(on)
    local me = chaos.player()
    if not me:exists() then return end
    PLAYER.SET_EVERYONE_IGNORE_PLAYER(me, on)
    if on then
        PLAYER.SET_MAX_WANTED_LEVEL(0)
        PLAYER.CLEAR_PLAYER_WANTED_LEVEL(me)
    else
        PLAYER.SET_MAX_WANTED_LEVEL(5)
    end
end

chaos.effect{
    name = "Ignored by Everyone",
    category = "Peds",
    metaCategory = "Harmless",
    type = "long",
    desc = "NPCs and police act like you aren't even there.",
    start = function() setIgnore(true) end,
    tick = function()
        local me = chaos.player()
        if me:exists() then PLAYER.CLEAR_PLAYER_WANTED_LEVEL(me) end
    end,
    stop = function() setIgnore(false) end,
}
