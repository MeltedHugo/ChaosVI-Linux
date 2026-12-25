-- Cycles the game's camera distance/first-person mode cleanly.
chaos.effect{
    name = "Change Camera",
    category = "Player",
    metaCategory = "Harmless",
    type = "instant",
    desc = "Switches your camera view mode.",
    start = function()
        if not chaos.cycleCamera() then
            chaos.run(function()
                chaos.wait(350)
                for _ = 1, 3 do
                    PAD.SET_CONTROL_VALUE_NEXT_FRAME(0, "INPUT_NEXT_CAMERA", 1.0)
                    chaos.wait(0)
                end
            end)
        end
    end,
}
