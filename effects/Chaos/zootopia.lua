-- Every human ped nearby (mission NPCs and the player included, even in cutscenes) wears a fursuit without changing police behavior.
chaos.effect{
    name = "Zootopia",
    category = "Peds",
    metaCategory = "Harmless",
    type = "long",
    desc = "Every human ped around you (including mission NPCs and you) puts on a fursuit without changing police behavior, then changes back when it ends.",
    usable = function() return not chaos.zootopia() end,
    start = function() chaos.zootopia(true) end,
    stop = function() chaos.zootopia(false) end,
}
