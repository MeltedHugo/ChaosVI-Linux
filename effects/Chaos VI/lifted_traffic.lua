chaos.effect{
    name = "Lifted Traffic",
    category = "Vehicles",
    metaCategory = "Harmless",
    type = "long",
    desc = "Every vehicle around you is lifted: ride height 50 front and rear, NVSpeed Off-Road Tires and Race Prep 25 wheels. Their own parts come back after.",
    start = function() chaos.liftTraffic(true) end,
    stop = function() chaos.liftTraffic(false) end,
}
