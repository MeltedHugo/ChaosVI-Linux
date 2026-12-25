chaos.effect{
    name = "Remove Current Vehicle",
    category = "Vehicles",
    metaCategory = "Difficult",
    type = "instant",
    desc = "Your vehicle vanishes and you fly on at its speed. You land safely.",
    start = function() chaos.removeVehicle() end,
}
