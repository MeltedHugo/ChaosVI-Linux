# Chaos VI Linux Port

<p align="center">
  <img src="banner.jpg" alt="Chaos VI" width="100%">
</p>

A native Linux **PengVIn Mod ABI v1** port of **Chaos VI** (originally by **Ghostdudes**) with stability guards, Vulkan post-process shaders, OBS integration, and streaming voting support.

## Highlights

- **283 Lua Chaos Effects** across 9 categories (120 in `ChaosVI Originals`, 163 in `Chaos`), including 40 real-time Vulkan screen shader effects.
- **Native Vulkan Overlay & Shaders** — renders the timer bar, active effects, menu, splash screen, and pre-upscale post-process shaders directly inside PengVIn.
- **Streaming & Voting Ready** — supports **Twitch** and **Owncast** (public guest WebSocket or Integration token) voting, with an OBS Browser Source ballot (`http://127.0.0.1:9091`, `520 × 400`) and `obs-vkcapture` support out of the box via `chaos-vi-bridge`.
- **Stability Guards** — automatically pauses timers and cleans up active effects during fades, loading screens, death, and pause/map menus, and blocks unsafe teleports during cutscenes.

## Controls

- **`Ctrl + L`** — Toggle Chaos Mode
- **`Ctrl + .`** — Open Chaos VI Menu
- **`Ctrl + ,`** — Open Effect List
- *(Configurable in **PengVIn → Hotkeys**; per-effect hotkeys in **Chaos VI Settings → Hotkeys**.)*

## Installation

### PengVIn Launcher (Recommended)

The easiest way to install and update **Chaos VI** is directly through the PengVIn launcher:

1. Open **PengVIn → Mods → Browse → Sources**.
2. Add this repository URL:
   ```text
   https://github.com/MeltedHugo/ChaosVI-Linux
   ```
3. Install **Chaos VI** and enable it in **Mods** (`enabled = false` by default). Settings (`ChaosVI.ini`) are stored in PengVIn's persistent mod data folder.

### Prebuilt Release

Download `chaos-vi-linux-x86_64.tar.gz` from [GitHub Releases](https://github.com/MeltedHugo/ChaosVI-Linux/releases) and extract into your PengVIn mods directory:

```bash
mkdir -p ~/.local/share/PengVIn/mods
tar -xzf chaos-vi-linux-x86_64.tar.gz -C ~/.local/share/PengVIn/mods
```

Enable **Chaos VI** in PengVIn (`enabled = false` by default). Settings (`ChaosVI.ini`) are stored in PengVIn's persistent mod data folder.

### From Source

Requires Rust (`cargo`, edition 2024), `gcc`/`g++`, and `libcurl` headers:

```bash
./install.sh            # Release build + install
./install.sh --quick    # Fast dev build + install
./install.sh --lua-only # Sync Lua effects & mod.toml only
```

## Streaming & Voting (Optional)

- **OBS Game Capture:** Install `obs-vkcapture` and set `OBS_VKCAPTURE = "1"` under `[driver.env]` in `~/.config/PengVIn/config.toml`.
- **OBS Ballot Overlay:** Enable a voting source in **Chaos VI Menu → Voting**, keep **Show Overlay** ON (and **Show Votes On Screen** OFF for OBS-only ballots), and add an OBS Browser Source for `http://127.0.0.1:9091` (`520 × 400`).
- **Owncast (Remote VPS):** Set your **Owncast URL** (e.g. `https://stream.example.com`) and enable **Owncast Voting**. Leave **Owncast Token** blank for public chat (`POST /api/chat/register` + WebSocket), or paste an Admin Integration Access Token (`HAS_ADMIN_ACCESS`) if required.

## Managing Effects In-Game

Open **Chaos VI Menu (`Ctrl + .`) → Enable / Disable Effects** to toggle whole meta-categories (**Certainly Deadly**, **Probably Deadly**, **Difficult**, **Annoying**, **Harmless**, **Screen Effects**, plus **Uncategorized** if any custom effects omit `metaCategory`), apply quick presets (**No Deadly Effects**, **Harmless Only**, **Enable Everything**), or drill into any category to enable/disable individual effects. Changes persist automatically to `ChaosVI.ini`. Use **Choose Effects** for fine-grained probability weights (`0`–`10`).

## Creating Custom Effects

Create a pack folder at `ChaosVI/effects/<YourPack>/` inside PengVIn's persistent mod data directory (`~/.local/share/PengVIn/mods/.pengvin/data/chaos-vi/ChaosVI/effects/MyPack/` — preserved across launcher updates), optionally with a `pack.json` (`name`, `author`, `description`, `version`, `link`), and add `.lua` files defining effects with `chaos.effect{ ... }`. Files whose names start with `_` are treated as shared helper modules rather than effects. Click **Chaos VI Menu → Reload Effects** to load edits without restarting the game.

| Field | Required | Description |
| --- | --- | --- |
| `name` | Yes | Unique display name shown in menus, ballots, and active effect overlays. |
| `category` | Yes | Gameplay category (`"Player"`, `"Vehicles"`, `"Peds"`, `"World"`, `"Weather"`, `"Time"`, `"Teleport"`, `"Props"`, `"Meta"`, etc.). |
| `metaCategory` | No | Risk/style group in **Enable / Disable Effects**: `"Certainly Deadly"`, `"Probably Deadly"`, `"Difficult"`, `"Annoying"`, `"Harmless"`, `"Screen Effects"`, or a custom group name. If omitted, the effect is placed in **`"Uncategorized"`**. |
| `type` | No | `"instant"` (default), `"short"`, `"long"`, or `"meta"`. |
| `desc` | No | Description shown in the menu tooltip. |
| `duration` | No | Fixed length in seconds (`> 0`), overriding the Timing setting. |
| `weight` / `startsOff` | No | Default probability weight (`1`–`10`, default `5`) and whether the effect starts disabled (`true`/`false`). |
| `conflict` | No | Conflict group name (two active effects sharing a group never run together). |
| `usable` / `start` / `tick` / `stop` | `start` or `tick` | Lifecycle callbacks (`start()` once, `tick(dt)` every frame, `stop()` cleanup, `usable()` returning a boolean). |

Example (`effects/MyPack/my_effect.lua`):

```lua
chaos.effect{
    name = "Speedy Boi",
    category = "Player",
    metaCategory = "Harmless", -- or "Certainly Deadly", "Probably Deadly", "Difficult", "Annoying", "Screen Effects", or omit for "Uncategorized"
    type = "short",
    desc = "Temporarily boosts your sprint speed.",
    start = function() chaos.notify("Gotta go fast!") end,
    tick = function(dt) PLAYER.SET_RUN_SPRINT_MULTIPLIER_FOR_PLAYER(chaos.playerId(), 1.49) end,
    stop = function() PLAYER.SET_RUN_SPRINT_MULTIPLIER_FOR_PLAYER(chaos.playerId(), 1.0) end,
}
```

---

## Effects (283)

### Meta (11)

| Effect | Type | Description |
| --- | --- | --- |
| 0.5x Chaos Speed (Meta) | `meta` | The timer to the next effect runs at half speed. |
| 0.5x Effect Duration (Meta) | `meta` | New effects run for half their time. |
| 2x Chaos Speed (Meta) | `meta` | The timer to the next effect runs twice as fast. |
| 2x Effect Duration (Meta) | `meta` | New effects run for double their time. |
| 5x Chaos Speed (Meta) | `meta` | The timer to the next effect runs five times as fast. |
| Combo Time (Meta) | `meta` | Each time the timer runs out, two more random effects come with the new one. |
| Double Combo Time (Meta) | `meta` | Each time the timer runs out, four more random effects come with the new one. |
| No Chaos (Meta) | `meta` | The timer stops and every effect ends; nothing starts until it's over. Enjoy the quiet. |
| Nothing | `short` | Does absolutely nothing. Relax... probably. |
| Re-Invoke Recent Effects (Meta) | `instant` | The last three effects happen again. |
| What's Happening? (Meta) | `meta` | The timer bar and the effect list are replaced by just "What's Happening?". |

### Peds (42)

| Effect | Type | Description |
| --- | --- | --- |
| Aimbot Peds | `short` | NPCs never miss a shot. |
| Animal Rain | `short` | Animals of every kind fall from the sky around you: gators, sharks, flamingos, frogs... |
| Cowering Peds | `short` | Every nearby pedestrian drops down and cowers in terror. |
| Dance Party | `short` | Everyone on foot around you (you included, cancellable by moving) starts dancing. |
| Disarm All Peds | `instant` | Every NPC around you drops their weapons and ammo. |
| Everyone Flees | `short` | Everyone runs from you, drivers too. |
| Everyone Hates You | `long` | Everyone nearby comes at you with their fists. |
| Everyone Is Huge | `long` | Everyone grows to twice their size, you included. |
| Everyone Is Small | `long` | Everyone shrinks to half size, you included. |
| Everyone Jumps | `short` | Everyone on foot around you keeps jumping. |
| Everyone Out | `instant` | Everyone in the vehicles around you gets out. |
| Explosive Peds | `short` | Anyone near you who gets hurt, knocked over or killed blows up. |
| Fanclub | `short` | Everyone nearby crowds behind you and follows you everywhere. |
| Friendly Companion | `long` | Spawns a loyal dog companion that follows and defends you. |
| Frozen Peds | `short` | Everyone around you is stuck where they stand, drivers and their cars too. |
| Ghost Town | `long` | Clears ambient pedestrians and traffic so the streets feel completely deserted. |
| Grenade Launchers For Everyone | `instant` | You and everyone around you get a grenade launcher. |
| Here Piggy Piggy Piggy | `instant` | Spawns 10 hostile wild boars around you. |
| Ignite Peds | `instant` | People around you catch fire, drivers too. |
| Ignored by Everyone | `long` | NPCs and police act like you aren't even there. |
| Inaccurate Peds | `short` | Stormtrooper aim — NPCs miss almost everything and fire mostly blanks. |
| Invincible Peds | `long` | Nobody around you can be hurt. |
| Invisible Peds | `long` | Everyone around you turns invisible. |
| Kill All Cops | `instant` | Every nearby police officer drops dead. |
| Kill All Nearby Peds | `instant` | Everyone nearby drops dead silently. |
| Lovers to Enemies | `instant` | Your partner spawns 20 m away armed with a rocket launcher and tries to kill you. |
| Mitosis on Ped Death | `long` | Killed NPCs split into two replacements. |
| Obliterate Nearby Peds | `instant` | The people nearest you blow up. |
| One-Punch Peds | `short` | NPC melee punches kill you in a single hit. |
| Ped Rain | `short` | People of every kind fall from the sky around you: cops, gang members, tourists, story characters... |
| Peds Go Flying | `short` | Everyone on foot around you is knocked off their feet and sent flying, high and away from you, and anyone who comes near after. |
| Peds Riot | `long` | Every NPC within about 120 m gets a random set of weapons and fights the nearest other one, and you. |
| Predator Attack | `short` | Aggressive panthers and bears hunt you down, then scatter or chase NPCs once over. |
| Ragdoll Everyone | `instant` | Knocks you and everyone around you flat on the ground. |
| Sacrificial Circle | `instant` | Six hostile launcher-wielding mercenaries surround you in a circle. |
| Spawn Police | `instant` | A cop or two appear right next to you, and they're after you. |
| Stop and Stare | `short` | Everyone nearby stops dead in their tracks and stares right at you. |
| Surprise Passengers | `instant` | People nearby are suddenly sitting in your vehicle's free seats. |
| Teleport All Peds To You | `instant` | Teleports nearby pedestrians right around you. |
| There Aren't Cougars in Missions | `instant` | Spawns a hostile Florida panther right behind you that attacks immediately. |
| Walk Off | `instant` | Everyone nearby exits their cars and walks off. |
| Zootopia | `long` | Every human ped around you (including mission NPCs and you) puts on a fursuit without changing police behavior, then changes back when it ends. |

### Player (66)

| Effect | Type | Description |
| --- | --- | --- |
| 1% Chance of Death | `instant` | Rolls a 1% chance to drop dead on the spot. |
| 1HP | `instant` | Your health drops to 1: the next hit takes you down. |
| Animal Planet | `long` | You become a random animal (a water one if you're swimming) until it runs out, then yourself again. In a vehicle you land on its roof. |
| Autorun | `short` | You never stop sprinting forward on foot. |
| Big Head Mode | `long` | Your head grows to cartoon size. |
| Caveman Combat | `short` | Melee weapons only — firearms are disabled. |
| Change Camera | `instant` | Switches your camera view mode. |
| Disable Aiming | `long` | Hip-fire only — aiming is disabled. |
| Disable Forward/Backwards Movement | `short` | No moving forward or backward (or accelerating/braking). |
| Disable Left/Right Movement | `short` | Straight ahead or bust — sideways movement and steering are disabled. |
| Disable Shooting | `long` | Guns, melee attacks, explosives, and vehicle weapons will not fire. |
| Drop Current Weapon | `instant` | You drop the weapon in your hands. |
| Drunk | `long` | You've had a few too many. |
| Explosive Ammo | `short` | Your bullets explode where you aim. |
| Fire Bullets | `short` | Your bullets ignite whatever you shoot. |
| First Person | `short` | The camera goes into first person until it runs out. |
| Forced Aim | `short` | You can't stop aiming while holding a firearm. |
| Forced Look Behind | `short` | Locks your view looking strictly behind you on foot and inside vehicles. |
| Forced Walk | `long` | No running on foot — slow stroll only. |
| Full Heal | `instant` | Health back to full. |
| Ghostly | `long` | You and your vehicle turn half see-through like a ghost. |
| God Mode | `short` | Nothing hurts you for a while. |
| Gravity Guns | `short` | Aim to grab vehicles or people, shoot to launch them away. |
| HelixSnake Mode | `short` | Movement inputs physically launch you in camera direction. |
| Huge Player | `long` | You grow to twice your size. |
| Hyper Sprint | `short` | Usain Bolt sprint speed on foot with full sprinting animation and steering. |
| Ignite Player | `short` | You're on fire, and it keeps burning. |
| Invert Current Velocity | `instant` | Flips your velocity in the exact opposite direction. |
| Invisible | `long` | You can't be seen. |
| Kickflip | `instant` | You, or your vehicle, pop up, do a barrel roll, land and carry on. |
| Little Fella | `long` | You shrink to half your size. |
| Low FOV | `short` | Zooms the view in 2x cleanly without glitching camera controls. |
| Most Wanted | `instant` | Five stars. |
| Never Wanted | `long` | The police lose interest in you. |
| No Collision | `long` | Walk or drive straight through traffic, parked cars, people, and props. |
| No Health Regen | `long` | Your health stops regenerating. |
| No Pausing | `long` | Neither the pause menu nor the map can be opened. |
| No Ragdolls | `short` | Neither you nor nearby NPCs can ragdoll. |
| No Sprint or Jump | `long` | You can't run or jump. |
| Pacifist | `long` | Hurt anyone, or any animal, and you burn to death. Shoot all you like: just don't hit anything alive. |
| Portal Guns | `short` | Your bullets teleport you to where they hit. |
| Quake Pro | `short` | Wide 1.5x Quake Pro field of view. |
| Ragdoll | `instant` | You fall over for a few seconds. |
| Ragdoll on Damage | `long` | Any damage you take knocks you straight into ragdoll. |
| Random Outfit | `instant` | You're dressed in a random outfit from the game's clothes: top, legs and shoes, maybe a jacket, hat or glasses. |
| Randomize Loadout | `instant` | Your weapons are swapped for a random set: at least one, some places left empty. |
| Recoil Chaos | `short` | Every shot kicks you hard backward. |
| Sideways Yeet | `instant` | You're flung about 30 m to one side as a ragdoll (in a vehicle, it is). You land safely. |
| Slide Run | `short` | Run around at normal speed without walking or running animations. |
| Slow Bleeding | `long` | You bleed visibly with blood pools and decals until dropping down to 1 HP. |
| Small Head Mode | `long` | Your head shrinks to a tiny pea. |
| Stop | `instant` | Halts all velocity dead in its tracks. |
| Super Jump | `long` | Jumping launches you sky-high (you land safely). |
| Suspect Is a Furry | `long` | You put on a fursuit head, and the police want you: +3 stars. Off again when it runs out (the stars stay). |
| Switch to Unarmed | `instant` | Puts your weapon away immediately. |
| Take a Piss | `instant` | You stop right where you are and take a leak. You can't move until you're done. |
| Take Damage | `instant` | Ouch — loses 33 HP. |
| Teleport Into Nearby Vehicle | `instant` | You're put in the nearest other vehicle: at the wheel if there's room, the driver thrown out if not. In a vehicle already, you jump to the next one. |
| Trigger Happy | `short` | Equips a gun (or gives you a pistol) with infinite ammo and won't let you stop firing. |
| Unlimited Ammo | `long` | Shoot endlessly without reloading. |
| Vehicular Bullets | `short` | Your guns shoot vehicles instead of bullets. |
| Wanted: +2 Stars | `instant` | The police take an interest. |
| Who Am I? | `long` | You wear a random stranger's look until it runs out: a man's as Jason, a woman's as Lucia. You're still you to the game (missions, phone, shops), and your own look comes back at the end. |
| Wrong Way | `instant` | Spins you 180 degrees around without slowing down. |
| Yeet | `instant` | You're thrown about 30 m into the air as a ragdoll (in a vehicle, it is). You land safely. |
| Zoom Zoom Cam | `short` | Rapidly pulses the camera zoom in and out. |

### Props (1)

| Effect | Type | Description |
| --- | --- | --- |
| Invisible Wall | `instant` | An invisible wall pops up right in front of you. Watch out. |

### Teleport (16)

| Effect | Type | Description |
| --- | --- | --- |
| Fake Fake Fake Fake Teleport | `instant` | There, back, there, back... and there for real this time. Probably. |
| Fake Fake Fake Teleport | `instant` | There, back, there for real... and back again. |
| Fake Fake Teleport | `instant` | A fake teleport that sends you back... then takes you there for real. |
| Fake Teleport | `instant` | Shows as a real teleport and takes you there; a few seconds later you're back where you were. |
| Teleport a Few Meters | `instant` | You blink a couple of metres away. |
| Teleport to Allied Crystal Stadium | `instant` | You're taken to Allied Crystal Stadium. |
| Teleport to Buckskin Swamp | `instant` | You're dropped in Buckskin Swamp. Mind the gators. |
| Teleport to Dawson Dam | `instant` | You're taken to Dawson Dam. |
| Teleport to Leonida State Prison | `instant` | You're taken to Leonida State Prison. |
| Teleport to Mile Zero Air Station | `instant` | You're taken to Mile Zero Air Station. |
| Teleport to the Lighthouse | `instant` | You're taken to the lighthouse in Lummox County. |
| Teleport to the Quarry | `instant` | You're taken to the quarry. |
| Teleport to Tortoise Head Power Station | `instant` | You're taken to Tortoise Head Power Station. |
| Teleport to Waypoint | `instant` | You're taken to the waypoint on your map. |
| Teleport to Wild Hog Point | `instant` | You're taken to Wild Hog Point. |
| Teleporter Malfunction | `short` | You keep blinking to random spots around the area. |

### Time (11)

| Effect | Type | Description |
| --- | --- | --- |
| Bullet Time | `short` | The game runs at a quarter speed. |
| Fake Crash | `instant` | The game freezes, stutters, turns into a slideshow or crawls to a stop... then carries on. |
| Forward Game Clock by a Day | `instant` | Skips forward by one in-game day. |
| Freeze Clock | `long` | The time of day freezes in place. |
| High Noon | `instant` | It's suddenly noon. |
| Midnight | `instant` | It's suddenly midnight. |
| Random Game Speed | `short` | Randomly speeds up and slows down time. |
| Reverse Game Clock by a Day | `instant` | Rewinds the calendar back by one in-game day. |
| Slow Motion | `short` | The game runs at half speed. |
| Superhot | `long` | Time only moves when you move or act. |
| Time Lapse | `short` | The clock races: a whole day in seconds. |

### Vehicles (72)

| Effect | Type | Description |
| --- | --- | --- |
| 2.5x Vehicle Power | `short` | Your vehicle gets 2.5x engine power. |
| 30 MPH Limit | `long` | No vehicle around you, yours included, goes faster than 30 mph. |
| Attach to Nearest Car | `short` | Sticks you onto the roof of the nearest traffic car. |
| Autopilot | `short` | AI takes the wheel and drives wherever it wants. |
| Beyblade | `short` | Every vehicle within 400 m spins like a top, boats too: parked ones and NPCs', not yours. |
| Boomazoom | `instant` | Your ride becomes a Boomazoom mobility scooter. On foot you get one wherever you are: walking, swimming, falling or flying through the air (you keep going, on the scooter). |
| Brake Failure | `short` | Your vehicle's brakes stop working. |
| Car Godmode | `long` | Your vehicle becomes indestructible. |
| Car Speedup | `instant` | Launches your vehicle forward at extreme speed. |
| Clean Car | `instant` | Sparkling clean vehicle. |
| Crazy Steering | `short` | Steering gently pulls left/right, softens, or partially inverts. |
| Cruise Control | `short` | Locks your vehicle's speed at a steady 36 km/h (22 mph). |
| Detonate Current Vehicle | `instant` | Your vehicle beeps for 5 seconds, faster and faster, then blows up. Get out! |
| Doors Fall Off | `instant` | Your vehicle's doors, hood and trunk come off. |
| Ejector Seat | `instant` | Out of your vehicle and straight up. You land safely. |
| Erratic Drivers | `short` | NPC drivers around you suddenly swerve, floor it or slam the brakes. |
| Euro Truck Simulator | `instant` | Spawns a Phantom semi-truck and puts you in the driver seat. |
| Exploding Traffic | `instant` | Every vehicle around you blows up. |
| Faulty Gas Pedal | `long` | Cuts engine power to 25%, caps top speed, and makes the throttle sputter. |
| Flapping Doors | `short` | Your vehicle's doors, hood and trunk keep flapping open and shut. |
| Flapping Traffic Doors | `short` | Every vehicle around you flaps its doors, hood and trunk like wings. |
| Flat Tire | `instant` | One of your vehicle's tires blows out down to the rim. |
| Flip Vehicle | `instant` | Your vehicle flips upside down, still going (already upside down, it's turned back over). |
| Freeze Car | `short` | Your vehicle freezes completely in place for 5 seconds. |
| Full Acceleration | `short` | Your vehicle won't stop speeding up. |
| Ghost Vehicles | `short` | Traffic turns invisible (floating passengers) and passes straight through you. |
| Give Random Car a Bomb | `instant` | Rigs a nearby car with a hidden bomb. |
| Handbrake Hopping | `short` | Pressing handbrake makes your vehicle hop. |
| Honk Boosting | `short` | Honking your horn gives your vehicle a turbo boost. |
| Hovering Cars | `short` | Vehicles hover just above the pavement. |
| Ignite All Cars | `instant` | Every vehicle around you catches fire. |
| Ignite Car | `instant` | Your vehicle bursts into flames. |
| Invisible Traffic | `long` | Other vehicles around you turn invisible. |
| Jumpy Traffic | `short` | Every vehicle around you, yours too, keeps hopping. |
| Kill Engine | `instant` | Your engine dies. |
| Kill Traffic Engines | `instant` | Every other vehicle's engine around you dies. |
| Launch Traffic | `short` | Every vehicle around you is thrown high into the sky, and every one you come near after. |
| LET IT RIP | `short` | Your own vehicle spins rapidly out of control. |
| Lifted Traffic | `long` | Every vehicle around you is lifted: ride height 50 front and rear, NVSpeed Off-Road Tires and Race Prep 25 wheels. Their own parts come back after. |
| Lock All Vehicles | `long` | Every vehicle around you is locked: no stealing. |
| Locked In | `short` | You can't get out of your vehicle until it runs out: the doors lock and you're put back in if you leave. |
| Make Car Dirty | `instant` | Coats your vehicle in heavy mud and maximum dirt. |
| Musical Chairs | `instant` | You swap to another free seat in your vehicle. |
| Need a Taxi? | `instant` | Spawns burning taxis around you — watch out! |
| Need for Speed | `short` | Stay above 25 mph while driving or your vehicle blows up (4 s grace period). |
| Non-Solid Car | `short` | Your vehicle passes straight through traffic, peds, and props. |
| Pinball | `short` | Traffic cars spin violently and rocket across the road like pinballs. |
| Pop Tires of Every Vehicle | `short` | Every tire of every vehicle around you bursts, yours too, and keeps bursting on any that comes near. |
| Public Transport | `instant` | Spawns a bus with an AI driver and seats you as a passenger. |
| Random Upgrade Current Vehicle | `instant` | Your vehicle gets random parts from the ones it takes: body kit, rims, tires, paint, livery, lights, tint, engine... |
| Random Upgrade Traffic | `short` | Every vehicle within 200 m, and every one you come near, gets random parts: body kit, rims, tires, paint, livery... |
| Random Vehicle | `instant` | The car you're in turns into a random other vehicle (any but trailers and trains) in a random version: you, your passengers and your speed carry over, and it starts without a key. On foot you get one where you are, and keep going in it. |
| Remove Current Vehicle | `instant` | Your vehicle vanishes and you fly on at its speed. You land safely. |
| Repair All Vehicles | `instant` | Every vehicle around you, yours too, is good as new. |
| Running on Fumes | `instant` | Your vehicle's tank drops to 5%. |
| San Andreas Car Camera | `short` | Low trailing arcade vehicle camera. |
| Spawn Dumptruck | `instant` | Drops a giant Dump truck right in front of you. |
| Spawn Jet | `instant` | Spawns a fighter jet right in front of you. |
| Spawn Tanks | `instant` | Four hostile tanks surround you. |
| Spawn Tug | `instant` | Spawns a tugboat on water or an Airtug on land. |
| Steer Bias (Left) | `short` | Your vehicle pulls hard to the left. |
| Steer Bias (Right) | `short` | Your vehicle pulls hard to the right. |
| Stuck Handbrake | `short` | Your vehicle's handbrake jams on once you start moving. |
| Stuck Horn | `short` | Your vehicle's horn won't stop blaring. |
| Teleport All Vehicles to You | `instant` | Pulls every nearby vehicle into a pile around you. |
| Traffic Magnet | `long` | Every driver around you tries to drive into you. |
| Turbo Boost | `instant` | Your vehicle shoots forward. |
| Unlatched Doors | `long` | All vehicle doors are unlatched and swing loose as cars turn and brake. |
| Vehicle OHKO | `long` | Your vehicle explodes on the slightest bump or damage. |
| Vehicle Rain | `short` | Vehicles of every kind fall from the sky around you, each in a random version (police, taxi, liveries...). |
| Vehicles Explode on Impact | `short` | Any vehicle near you that crashes blows up, yours too. |
| YELLOW CAR | `instant` | Spawns a taxi and puts you in the driver seat. |

### Weather (6)

| Effect | Type | Description |
| --- | --- | --- |
| Extreme Wind | `long` | Gale-force winds whip across the city and push everything sideways. |
| Hurricane | `long` | Hurricane weather. |
| Pea Soup | `long` | Thick fog. |
| Sandstorm | `long` | A sandstorm. |
| Thunderstorm | `long` | A thunderstorm rolls in. |
| Weather Roulette | `short` | The weather goes haywire and keeps changing every few seconds. |

### World (58)

| Effect | Type | Description |
| --- | --- | --- |
| 4K RTX Realistic ENB Simulator | `short` | Hyper-contrasty photorealistic reshade preset. |
| "It's easier to aim", they said | `short` | 4:3 stretched resolution for maximum competitive focus. |
| Anti-Gravity Zone | `short` | People and vehicles around you float up and hang in the air. |
| Anti-Portrait Mode | `short` | A black vertical box blocks the center, leaving only left and right sides visible. |
| Arced Screen | `short` | Curves the screen downward into a warped arc. |
| Auto-Rotate Screen | `short` | Continuously spins the entire screen 360 degrees. |
| BLOOOOOM | `short` | Recorded in 2008 racing game bloom. |
| Climate Change | `long` | Floods the entire map and slowly raises water to knee-deep where you stood; snaps back when it ends. |
| Colorful World | `short` | Bathes the world in animated rainbow color waves. |
| Console Experience | `short` | Locks your framerate to 20 FPS and simulates a 720p resolution. |
| Creepypasta Mode | `short` | Hyper-realistic blood vignette straight from 2011. |
| Deep Fried | `short` | Cranks contrast, saturation, and crunch to meme levels. |
| Dimension Warp | `short` | Warps and folds horizontal screen coordinates into repeating strips. |
| Drought | `long` | Removes all ocean, lake, and pond water until the effect ends. |
| DVD Screensaver | `short` | Hope the bouncing box hits the corner. |
| Earthquake | `short` | The ground shakes: camera jolts, cars bounce, people stumble. |
| Explosion Ahead | `instant` | A small explosion 15 m in front of you. |
| Flip Screen | `short` | Everything on your screen is upside down. |
| Folded Screen | `short` | Folds the viewport into mirrored accordion panels. |
| Fourth Dimension | `short` | Drives horizontal screen coordinates from the red channel. |
| FuuF | `short` | Symmetry mode: right half mirrored across the screen. |
| Goodbye | `short` | Leaves the camera behind for 5 seconds while you walk or drive away. |
| GTA 2 | `short` | Fixed top-down overhead camera centered on you that never rotates. |
| Hue Shift | `short` | Continuously cycles every color hue across the screen. |
| Hyper LSD Mode | `short` | Reality melts into high-speed rainbow waves. |
| Lag | `short` | Simulates awful 1500 ms ping: you and everything around you keep rubber-banding back. |
| Lights Out | `long` | City streetlights, headlights and police light bars go dark. |
| Literal Tunnel Vision | `short` | You can only see through a small peephole in the center. |
| Local Co-op | `short` | Splits the view into side-by-side duplicate screens. |
| Low Gravity | `long` | A quarter of normal gravity: huge jumps, slow falls, floaty cars. |
| Low Res Gaming | `short` | Drops your effective resolution to chunky 90p blocks. |
| LSD Trip | `short` | Psychedelic shifting rainbow colors. |
| Meteor Shower | `short` | Explosions rain down around you (not too close). |
| Mirrored | `short` | Left is right and right is left. |
| Negative | `short` | All colors are inverted like a photo negative. |
| Night Vision | `short` | Bright green night-vision goggles mode. |
| No Signal | `short` | Heavy TV static noise across the whole screen. |
| Noire | `short` | Black and white detective film look. |
| Pink | `short` | Everything turns aggressively pink. |
| Piss Filter | `short` | 2008 racing game color grading. |
| Portrait Mode | `short` | Ready for vertical short-form uploads. |
| Random Waypoint | `short` | Places a random waypoint blip on your radar and map. |
| Real VR Experience | `short` | Put on your cardboard headset. |
| RGB Land | `short` | Tints the world with animated RGB sine waves. |
| ScreercS | `short` | Symmetry mode: left half mirrored across the screen. |
| Screen Freakout | `short` | RGB color splitting, scanline tears, and chaotic screen jitter. |
| Shattered Screen | `short` | Cracks the screen into shifted glass shards. |
| Shockwave | `instant` | Everything around you is blown away. |
| Sick Cam | `short` | Tilts and sways the horizon like seasickness. |
| Spin Cam | `short` | Continuously orbits the camera around you. |
| Swapped Colors | `short` | Rotates and swaps the red, green, and blue color channels. |
| Textureless | `short` | Replaces textures with a flat grey surface. |
| Tiled Screen | `short` | Tiles the screen into a 3x3 miniature grid. |
| Too Much Information | `short` | Floods the HUD with massive live in-game telemetry. |
| Very Low Res Gaming | `short` | Drops your effective resolution to giant 38p blocks. |
| Virtual Boy | `short` | 1995 migraine simulator in glorious red and black. |
| Warped Cam | `short` | Pulses the screen between extreme fisheye and pincushion lens warp. |
| Zero Gravity | `short` | Vehicles drift off the ground and a jump floats you away. You land safely. |

---

## Credits & License

- **Chaos VI** originally created by **Ghostdudes** ([Chaos-VI](https://github.com/Ghostdudes/Chaos-VI))
- Linux PengVIn port & additions by **Ember**
- See [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)
