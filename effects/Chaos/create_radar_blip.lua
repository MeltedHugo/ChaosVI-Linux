-- Drops a giant objective blip on your map somewhere nearby and cleans it up on stop.
local blipId = 0

local function clearBlip()
    if blipId and blipId ~= 0 and HUD.DOES_BLIP_EXIST(blipId) then MAP._CLEAR_BLIP(blipId) end
    blipId = 0
end

chaos.effect{
    name = "Create Large Radar Blip",
    category = "World",
    metaCategory = "Annoying",
    type = "short",
    desc = "Places a giant mystery blip somewhere on your radar.",
    start = function()
        clearBlip()
        local me = chaos.player()
        if not me:exists() then return end
        local c = chaos.coords(me)
        local a = math.random() * 2.0 * math.pi
        local d = 150.0 + math.random() * 350.0
        blipId = MAP.BLIP_ADD_FOR_COORDS(0x85C4987B, chaos.vec(c.x + math.cos(a) * d, c.y + math.sin(a) * d, c.z))
        if blipId and blipId ~= 0 then HUD.SET_BLIP_SCALE(blipId, 4.5) end
    end,
    stop = clearBlip,
}
