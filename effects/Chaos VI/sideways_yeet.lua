chaos.effect{
    name = "Sideways Yeet",
    category = "Player",
    metaCategory = "Annoying",
    type = "instant",
    desc = "You're flung about 30 m to one side as a ragdoll (in a vehicle, it is). You land safely.",
    start = function()
        local a = math.random() * 2 * math.pi
        local v = chaos.vehicle()
        if v then
            chaos.push(v, math.cos(a) * 18, math.sin(a) * 18, 6)
        else
            chaos.throw(chaos.player(), chaos.vec(math.cos(a) * 24, math.sin(a) * 24, 9))
        end
    end,
}
