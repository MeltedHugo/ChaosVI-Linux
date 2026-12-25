-- Places a random objective blip on your radar and map and cleans it up on stop.
local blipId = 0

local function clearBlip()
    if blipId and blipId ~= 0 and HUD.DOES_BLIP_EXIST(blipId) then MAP._CLEAR_BLIP(blipId) end
    blipId = 0
end

chaos.effect{
    name = "Random Waypoint",
    category = "World",
    metaCategory = "Annoying",
    type = "short",
    desc = "Places a random waypoint blip on your radar and map.",
    start = function()
        clearBlip()
        local me = chaos.player()
        if not me:exists() then return end
        local c = chaos.coords(me)
        local a = math.random() * 2.0 * math.pi
        local d = 150.0 + math.random() * 350.0
        blipId = MAP.BLIP_ADD_FOR_COORDS(0x85C4987B, chaos.vec(c.x + math.cos(a) * d, c.y + math.sin(a) * d, c.z))
    end,
    stop = clearBlip,
}
