-- Blocks both the pause menu and map shortcuts (Esc, P, M, and frontend pause controls).
chaos.effect{
    name = "No Pausing",
    category = "Player",
    metaCategory = "Difficult",
    type = "long",
    desc = "Neither the pause menu nor the map can be opened.",
    start = function() chaos.noPausing(true) end,
    tick = function()
        chaos.noPausing(true)
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_FRONTEND_PAUSE", true)
        PAD.DISABLE_CONTROL_ACTION(0, "INPUT_FRONTEND_PAUSE_ALTERNATE", true)
        PAD.DISABLE_CONTROL_ACTION(2, "INPUT_FRONTEND_PAUSE", true)
        PAD.DISABLE_CONTROL_ACTION(2, "INPUT_FRONTEND_PAUSE_ALTERNATE", true)
    end,
    stop = function() chaos.noPausing(false) end,
}
