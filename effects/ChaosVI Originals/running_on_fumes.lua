-- The game's command that sets a vehicle's fuel (unnamed in the native list: 0x27AF2B2CB362AC7B, the share 0-1).
chaos.effect{
    name = "Running on Fumes",
    category = "Vehicles",
    metaCategory = "Annoying",
    type = "instant",
    desc = "Your vehicle's tank drops to 5%.",
    start = function()
        local v = chaos.vehicle()
        if v then _UNNAMED._0x27AF2B2CB362AC7B(v, 0.05) end
    end,
}
