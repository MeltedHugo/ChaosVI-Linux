-- On foot you go as a ragdoll and land safely (chaos.throw); a vehicle is pushed: its number is the change in speed.

chaos.effect{
    name = "Yeet",
    category = "Player",
    metaCategory = "Harmless",
    type = "instant",
    desc = "You're thrown about 30 m into the air as a ragdoll (in a vehicle, it is). You land safely.",
    start = function()
        local v = chaos.vehicle()
        if v then
            chaos.push(v, 0, 0, 22)
        else
            chaos.throw(chaos.player(), chaos.vec(math.random() * 2 - 1, math.random() * 2 - 1, 24))
        end
    end,
}
