# Changelog

All notable changes to **Chaos VI (PengVIn Linux Port)** are documented in this file.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and uses [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

> **For new releases:** Write changes under `## [Unreleased]`, then move them under a `## [X.Y.Z] - YYYY-MM-DD` heading matching your `vX.Y.Z` tag. When you push `vX.Y.Z`, [`.github/workflows/release.yml`](.github/workflows/release.yml) automatically extracts that section from this file to populate the GitHub Release description (above the install instructions).

## [Unreleased]

### Added
- **New Effects (`Chaos`, 5 effects):**
  - **Console Experience (`effects/Chaos/console_experience.lua`, `port/vh_host.cpp`, `port/lua_packs.inc`, `port/chaos_vi.cpp`, `port/screen_fx.comp`, `port/vulkan_fx.inc`):** Caps the game's frame pacing to `20 FPS` (`chaos.fpsLimit`, automatically suspended across transitions/pause menus and reset on stop/unload) and adds a Vulkan pre-upscale `720p` resolution filter (`FL_CONSOLE_720P`).
  - **Lag (`effects/Chaos/lag.lua`, `port/chaos_vi.cpp`):** Simulates packet-loss rubber-banding for the player (or active vehicle) plus nearby non-mission vehicles (`100 m`, up to `32`) and on-foot peds (`80 m`, up to `32`), guarded by `isCutsceneDisruptive` and live cutscene/teleport checks.
  - **Textureless (`effects/Chaos/textureless.lua`, `port/textureless_fx.inc`, `port/lua_packs.inc`, `port/vh_host.cpp`, `port/chaos_vi.cpp`):** Hooks `MainRender -> GBufEnd` (`chaos.canTextureless` / `chaos.textureless`) to clear `GBuf0` albedo to flat grey (`{0.35, 0.35, 0.35, 0.0}`) with proper D3D12X resource state tracking (`0x11D` -> `0x10E`), stripping surface albedo textures while preserving normals, lighting, shadows, sky, and UI.
  - **Climate Change (`effects/Chaos/climate_change.lua`, `port/water_fx.inc`, `port/lua_packs.inc`, `port/vh_host.cpp`, `port/chaos_vi.cpp`, `data/lua_natives.inc`):** Expands ocean quads and culling/texture bounds map-wide (`chaos.fullWater`) and gradually raises `WATER::_SET_GLOBAL_WATER_HEIGHT_OFFSET` to `0.5 m` above the player's trigger-time foot level, snapping back cleanly when stopped.
  - **Drought (`effects/Chaos/drought.lua`, `port/water_fx.inc`, `port/lua_packs.inc`, `port/vh_host.cpp`, `port/chaos_vi.cpp`):** Drains oceans, inland lakes, rivers, pools, and waterfalls (`chaos.noWater`) across both rendering and water-height/buoyancy queries (so drained basins can be walked and driven through without triggering swimming), restoring everything on stop or safety reset.
- **Isolated Dev Build Mode (`./install.sh --dev`):** Added a `--dev` / `-d` install flag that builds and deploys to `~/.local/share/PengVIn/mods/chaos-vi-dev/` with staged name `"Chaos VI (Dev)"`, version `<base>-dev.<sha>[+dirty]`, compiled `CHAOS_VI_NAME_OVERRIDE`/`CHAOS_VI_VERSION_OVERRIDE` metadata, `host.mod_id()`-aware fallback path resolution (`src/lib.rs`), and a `.pengvin/state.toml` coexistence warning when another Chaos VI install is enabled—without modifying tracked `Cargo.toml`, `Cargo.lock`, or `mod.toml`.

### Changed
- **Fade & Loading Transition Safety (`port/chaos_vi.cpp`, `port/lua_packs.inc`):** Kept non-cutscene-disruptive effects (such as `Big Head Mode`, size effects, and screen shaders) active with paused timers across live screen fades and loading screens, while stopping disruptive effects (including time-scale, script-camera, gravity, rain, spawn, and forced-action effects in `isCutsceneDisruptive`) and keeping full resets on player death/despawn.
- **Big Head Mode (`effects/ChaosVI Originals/big_head_mode.lua`, `port/chaos_vi.cpp`, `port/lua_packs.inc`):** Extended `Big Head Mode` to affect all nearby creatures — player, ambient NPCs, mission NPCs, and animals (`pedsWide` + `kHeadCtl`), re-validating entity parameter stores and restoring heads cleanly on stop or distance eviction.
- **README Banner:** Replaced the GitHub `README.md` header image with [banner.jpg](banner.jpg) (README-only) and removed the previous large icon file.

### Fixed
- **Anti-Gravity Zone (`effects/ChaosVI Originals/anti_gravity_zone.lua`):** Evicts entities leaving the `52 m` bubble cleanly, splits `32`-slot limits between `vehiclesWide` and `pedsWide` (swapping farther entries when crowded), wakes parked vehicle physics immediately, and lifts smoothly while preserving horizontal velocity.
- **Beyblade (`effects/ChaosVI Originals/beyblade.lua`):** Replaced per-frame `SET_ENTITY_ROTATION` pinning with smooth Z spinning paired with world-velocity preservation (`ENTITY::GET_ENTITY_VELOCITY` / `SET_ENTITY_VELOCITY`) and chassis friction override, so both parked and occupied vehicles spin like tops while continuing to move, slide, and collide naturally.

## [0.22.0] - 2026-12-26

### Added
- **Mod Icon & README Banner:** Added a `40×40` pixel-art [icon.png](icon.png) for the PengVIn Mods list (synced/packaged by `install.sh` and `.github/workflows/release.yml`) and a GitHub README-only [icon-lg.png](icon-lg.png) banner at the top of `README.md`.
- **Vulkan Shader Source:** Shipped `port/screen_fx.comp` GLSL source alongside the compiled pre-upscale post-process SPIR-V shader.

### Security
- **Locked Down Host Network Bridge & Proxy (`chaos-vi-bridge`, `port/bridge_game.cpp`, `src/lib.rs`):**
  - Removed the unauthenticated `127.0.0.1` TCP `CONNECT` proxy inside the isolated title network namespace; allowlisted HTTPS requests now connect directly over `$DIR/proxy.sock` via libcurl's `CURLOPT_OPENSOCKETFUNCTION`.
  - Restricted bridge `CONNECT` targets to an explicit allowlist (`api.github.com:443`, `raw.githubusercontent.com:443`, and the user-configured Owncast host/port), blocking private/loopback IP ranges unless explicitly configured for Owncast.
  - Added connect/idle timeouts and per-service/total connection limits, started `chaos-vi-bridge` and individual relays (`vkcapture`, Twitch, fallback HTTP overlay, allowlisted proxy) strictly on demand, and replaced `/tmp/pengvin-chaos-bridge` fallback with a unique `0700` directory verified for ownership.
  - Adopted PengVIn ABI 1.6 `host.http` and `host.net.listen_host_loopback` when available, falling back to `chaos-vi-bridge` only on older runtimes.
- **Lua Bytecode Sandbox Hardening (`port/lua_packs.inc`):** Disabled global `load()` and `string.dump()` so Workshop Lua packs cannot load or execute binary Lua 5.4 bytecode.
- **Local Overlay HTTP Server Hardening (`port/chaos_vi.cpp`):** Added a `5 s` header/idle read timeout for non-WebSocket connections, sliced header parsing strictly at `\r\n\r\n`, and validated HTTP `Host` and WebSocket `Origin` headers to localhost / local file origins.
- **Config File & libcurl Hardening (`port/menu.inc`, `port/owncast.inc`, `port/workshop.inc`):** Created `ChaosVI.ini` atomically with mode `0600` (`O_NOFOLLOW | O_EXCL`) to protect Owncast access tokens, and restricted `CURLOPT_PROTOCOLS_STR`, `CURLOPT_REDIR_PROTOCOLS_STR`, and `CURLOPT_MAXREDIRS` in libcurl requests.

### Changed
- **Removed TikTok Voting:** Removed all TikTok voting support, menu settings, notices, and catalog/README references.
- **Documentation, Packaging & Notices (`README.md`, `THIRD_PARTY_NOTICES.md`, `src/lib.rs`, `.github/workflows/release.yml`):**
  - Linked upstream `Ghostdudes/Chaos-VI` in `README.md`, updated custom Lua effect pack instructions to point to PengVIn's persistent `data_dir` (`~/.local/share/PengVIn/mods/.pengvin/data/chaos-vi/ChaosVI/effects/<Pack>/`), and fixed `THIRD_PARTY_NOTICES.md` ViceHook attribution.
  - Stopped modifying `mod_dir` at runtime when staging Lua effects (using `data_dir` only), and removed `--clobber` from `.github/workflows/release.yml` so tagged release assets stay immutable.
- **Automated Version & Metadata Sync (`build.rs`, `port/chaos_vi.cpp`, `port/vh_host.cpp`, `port/workshop.inc`, `AGENTS.md`):** Propagated `Cargo.toml` version at compile time into `CHAOS_VI_VERSION` / `kVersion` and embedded `.pengvin.mod` ELF metadata (`Chaos VI`), pointed the update checker to `MeltedHugo/ChaosVI-Linux`, and documented the release checklist in `AGENTS.md`.

### Fixed
- **OBS Overlay Startup Race & Custom Port Support (`port/chaos_vi.cpp`, `src/lib.rs`):**
  - Fixed a startup race where `syncBridgeConfig()` had `chaos-vi-bridge` pre-bind host `127.0.0.1:<port>` before `srvLoop()` called `host_net.listen_host_loopback`, causing `-EADDRINUSE` and making the OBS overlay unreachable; the bridge HTTP relay now starts only if `host_net` returns `-ENOSYS` and title-side bind succeeds (with state-change logging).
  - Strictly validated custom overlay ports (`1024–65535`) and supported forwarding any valid port rather than only `9091–9093`.
- **1024-FD `select()` / `FD_SET()` Overflow (`port/chaos_vi.cpp`, `port/owncast.inc`, `port/win_compat.h`):** Replaced `select()` / `FD_SET()` calls in Twitch IRC, Owncast, and the overlay HTTP server with `poll()` to prevent crashes when open descriptors reach `>= 1024`.
- **Thread, FFI & Socket Hygiene (`port/vh_host.cpp`, `port/bridge_game.cpp`, `port/chaos_vi.cpp`, `port/chaos_vi_bridge.c`, `port/workshop.inc`, `port/owncast.inc`):** Wrapped C++ `extern "C"` entrypoints in `try`/`catch`, joined worker threads cleanly on shutdown, initialized `curl_global_init()` once via `std::call_once`, closed pipes/fds on `pthread_create` failure, and bounds-checked `sun_path` formatting.
- **Vulkan Pre-Upscale Descriptor Safety (`port/vulkan_fx.inc`):** Ring-buffered pre-upscale `VkDescriptorSet` updates across resize/reallocation so active GPU frames never race on overwritten descriptor sets.
- **`mod.toml` Duplicate Key:** Removed the duplicate `description` entry left over from the TikTok removal edit.

## [0.21.0] - 2026-12-26

### Added
- **Timestamped Logs:** Added local `[YYYY-MM-DD HH:MM:SS.mmm]` wall-clock timestamps across all Chaos VI, Vulkan shader, Lua, and bridge log lines (`chaos-vi.log`).

### Changed
- **Cleaner, Less Verbose Logging:**
  - Replaced ~280 per-file Lua load lines on startup/reload with one concise summary line per pack (keeping all Lua errors and warning only if a non-helper script registers zero effects).
  - Rate-limited live `perf: hitch` alerts to genuine Chaos VI CPU spikes (`>= 15 ms` own work or `> 250 ms` stall alongside `>= 5 ms` own work, max `3` per effect), raised `perf: starting/stopping` slow threshold to `20 ms`, and only log per-effect `perf:` summaries when an effect hits `>= 5 ms` tick / `>= 10 ms` frame time.
  - Gated `safety guard: gameplay resumed after transition` on transitions that actually stopped active effects, clarified empty vote results, logged object pool stats once per session, and removed temporary/periodic debug logs from *Ghost Vehicles*, *Trigger Happy*, and *Peds Riot* / *Everyone Hates You*.

## [0.20.0] - 2026-12-25

### Added
- **Screen Shader Effects (`Chaos`, 5 Vulkan compute effects):**
  - *Arced Screen*, *Colorful World*, *Dimension Warp*, *Fourth Dimension*, and *RGB Land* (`World`, `Screen Effects`, `short`).
- **Peds & Companion Effects (`Chaos`, 5 effects):**
  - *Stop and Stare* (`Annoying`, `short`), *Cowering Peds* (`Harmless`, `short`), *Fanclub* (`Annoying`, `short`), *Ghost Town* (`Harmless`, `long` — also disables ambient road population to clear distant traffic), and *Friendly Companion* (`Harmless`, `long` — loyal dog defender).
- **Pool-Backed Entity Scanning:** Added `chaos.allPeds` / `chaos.allVehicles` and upgraded `pedsWide`, `vehiclesWide`, `nearbyPeds`, and `nearbyVehicles` to merge `worldGetAll` pool scans with `GET_PED_NEARBY_*`, allowing wide-radius ped and vehicle effects to reach across the full loaded pool.

### Fixed
- **Beyblade (`ChaosVI Originals`):** Wakes sleeping physics and releases handbrakes on parked cars while spinning yaw cleanly every frame via `ENTITY.SET_ENTITY_ROTATION` + `ENTITY.SET_ENTITY_ANGULAR_VELOCITY` so both parked and occupied vehicles spin around the player.

## [0.19.0] - 2026-12-25

### Added
- **Cutscene Protection System:** Enables god mode and anti-ragdoll on the player (and the player's cutscene vehicle), disables collisions between non-mission/chaos-spawned entities (falling cars, peds, animals, traffic) and the player/cutscene vehicle, pauses script-camera/self-control overrides via `chaos.inCutscene()` + `chaos.scriptCam()`, and keeps purely visual effects (e.g. *Who Am I?*, *Big Head Mode*, shaders) and background world chaos running without interrupting cutscenes.
- **Zootopia (`Peds`, `Harmless`, `long`):** Dresses every nearby human ped (including mission NPCs, cutscene actors, and the player) in a fursuit without changing police behavior, then restores their original outfits when the effect ends.
- **There Aren't Cougars in Missions (`Peds`, `Probably Deadly`, `instant`):** Spawns a hostile Florida panther (`crm_panther_florida_m_00` / `crm_panther_florida_f_00`) right behind the player that attacks immediately (cutscene-guarded, active in missions).
- **Screen Shader & Camera Effects (`Chaos`, 12 effects):**
  - **Vulkan Compute Shaders (`Screen Effects`, `short`):** *Auto-Rotate Screen*, *Folded Screen*, *Hue Shift*, *Local Co-op*, *Screen Freakout*, *Shattered Screen*, *Swapped Colors*, *Tiled Screen*, and *Warped Cam*.
  - **Camera Effects (`short`, cutscene-guarded):** *Zoom Zoom Cam* (`Player`, `Annoying`), *Sick Cam* (`World`, `Annoying`), and *Spin Cam* (`World`, `Difficult`).

### Changed
- **BREAKING — Effect Pack & Effect Renames (`ChaosVI Originals`, `Chaos`, `Random Waypoint`):**
  - Renamed shipped effect packs from `Chaos VI` -> `ChaosVI Originals` (`ChaosVI/effects/ChaosVI Originals/`) and `ChaosModV Classics` -> `Chaos` (`ChaosVI/effects/Chaos/`). Any external tools, scripts, or custom modifications targeting the old pack folder/pack names must be updated (custom user packs in `ChaosVI/effects/` are unaffected).
  - Renamed *Create Large Radar Blip* (`create_radar_blip.lua`) -> *Random Waypoint* (`effects/Chaos/random_waypoint.lua`) and removed the non-functional blip scaling; saved per-effect weights/toggles/hotkeys for *Create Large Radar Blip* in `ChaosVI.ini` do not carry over automatically to *Random Waypoint*.
  - Automated upgrade cleanup removes retired `Chaos VI` / `ChaosModV Classics` pack directories and stale shipped Lua files from PengVIn's `data_dir` (and `mod_dir` during installs) on startup so both packs regenerate cleanly without duplicate effects.

### Fixed
- **Script-camera cutscene handoff (`CAM.IS_CAM_RENDERING` guard):** Updated all script-camera effects (*San Andreas Car Camera*, *Forced Look Behind*, *Goodbye*, *GTA 2*, *Quake Pro*, *Sick Cam*, *Spin Cam*, *Zoom Zoom Cam*) to check `CAM.IS_CAM_RENDERING(cam)` before calling `CAM.RENDER_SCRIPT_CAMS(false, ...)` so tearing down a Chaos camera does not accidentally disable an active mission/cutscene script camera.

## [0.18.0] - 2026-12-25

### Added
- **Enable / Disable Effects menu (`Chaos VI -> Enable / Disable Effects`):** Toggle entire meta-categories (**Certainly Deadly**, **Probably Deadly**, **Difficult**, **Annoying**, **Harmless**, **Screen Effects**, custom pack meta-categories, or **Uncategorized** when omitted) on/off via master switches, use one-click presets (**Enable Everything**, **No Deadly Effects**, **Harmless Only**), or open each meta-category to toggle individual effects cleanly—persisted automatically to `ChaosVI.ini`.
- **Lua-defined `metaCategory` field:** Moved meta-category assignment into each `.lua` effect file (`metaCategory = "..."`) with dynamic `"Uncategorized"` fallback and custom effect authoring docs in `README.md`.

### Changed
- Reduced default selection weight on real cross-map teleport effects (`weight = 1` on landmark teleports; `weight = 2` on *Teleport to Waypoint*, *Fake Fake Teleport*, and *Fake Fake Fake Fake Teleport*) while keeping returning fake teleports (*Fake Teleport*, *Fake Fake Fake Teleport*) at default frequency.

### Fixed
- Locked the player's wanted level to its pre-teleport value during **Fake Teleport** and **Fake Fake Fake Teleport** (and cleared the lock afterward, including on coroutine abort) so temporary stops in restricted areas like Leonida State Prison or Mile Zero Air Station do not raise wanted stars.
- Fixed truncated escaped-quote strings in `README.md` (`What's Happening? (Meta)` description and `"It's easier to aim", they said` title).

## [0.17.0] - 2026-12-24

### Added
- **Over 80 new effects in `ChaosModV Classics`** (254 total effects), spanning player, weapon, camera, physics, vehicle, NPC, clock, and world chaos:
  - **Camera & UI:** *Too Much Information* (multi-panel live game telemetry), *GTA 2* (fixed top-down overhead camera), *Quake Pro*, *Low FOV*, *San Andreas Car Camera*, *Goodbye*, *Change Camera*, *Forced Look Behind*, *No Pausing*, *Create Large Radar Blip*, and inverted *Anti-Portrait Mode* center blackout.
  - **Player & Combat:** *Lovers to Enemies*, *Drop Current Weapon*, *Switch to Unarmed*, *Unlimited Ammo*, *Disable Shooting*, *Disable Aiming*, *Disable Forward/Backwards Movement*, *Disable Left/Right Movement*, *Forced Walk*, *Hyper Sprint*, *Slide Run*, *Super Jump*, *Take Damage*, *1% Chance of Death*, *Slow Bleeding*, *No Ragdolls*, *Ragdoll Everyone*, *Ragdoll on Damage*, *Pinball*, *Gravity Guns*, *Portal Guns*, *Fire Bullets*, *Vehicular Bullets*, and *Caveman Combat*.
  - **Vehicles & Traffic:** *Autopilot*, *Car Godmode*, *Vehicle OHKO*, *Car Speedup*, *Clean Car*, *Make Car Dirty*, *Crazy Steering*, *Cruise Control*, *Euro Truck Simulator*, *Faulty Gas Pedal*, *Freeze Car*, *Give Random Car a Bomb*, *Handbrake Hopping*, *HelixSnake Mode*, *Honk Boosting*, *Hovering Cars*, *Ignite Car*, *Ignite All Cars*, *Invert Current Velocity*, *LET IT RIP*, *Need a Taxi?*, *Non-Solid Car*, *No Collision*, *Public Transport*, *Spawn Dumptruck*, *Spawn Jet*, *Spawn Tug*, *Steer Bias (Left)*, *Steer Bias (Right)*, *Stop*, *Teleport All Vehicles to You*, *Walk Off*, *Wrong Way*, and *YELLOW CAR*.
  - **Peds, World & Time:** *Here Piggy Piggy Piggy* (10 hostile wild boars), *Aimbot Peds*, *Inaccurate Peds*, *Disarm All Peds*, *Kill All Cops*, *Kill All Nearby Peds*, *Mitosis on Ped Death*, *Sacrificial Circle*, *Teleport All Peds To You*, *Forward Game Clock by a Day*, *Reverse Game Clock by a Day*, *Random Game Speed*, and *Nothing*.
- **Engine & Lua API:** Added custom per-effect duration support, `chaos.cycleCamera()`, optional preset hashes in `chaos.spawnVehicle()`, `chaos.dressDefault()` for story character appearances, and a `Low FOV` zoom shader.
- **Effects List UX:** Require explicit Search activation so WASD driving still works with the list open, and preserve cursor position, search text, and filters when reopening the list.

### Fixed
- *Quake Pro*: Removed camera transition lag and unlocked weapon switching.
- *Slow Bleeding*: Spawn continuous floor blood pools while active and stop damage cleanly at 1 HP.
- *No Collision*: Hardened handling of parked cars, roadside props, and vehicle trunks to avoid collisions and instability.
- *Need a Taxi?* & *YELLOW CAR*: Fixed invisible vehicle spawns by spawning visible Minivan Taxis.
- *Make Car Dirty*: Cleared wet sheen and reapplied dirt/mud so grime is clearly visible.
- *Hyper Sprint*: Switched to probed ground movement boosts with sprinting animations.
- *GTA 2* & *Forced Look Behind*: Locked fixed overhead camera rotation in *GTA 2* and locked vehicle camera angle in *Forced Look Behind*.
- *Freeze Car* & *Goodbye*: Synced actual effect behavior with the 5-second countdown bar.
- *Disable Shooting*: Enforced full weapon firing and attack control locks.
- *Lua pack loader*: Fixed `snprintf` formatting by passing `.c_str()` instead of `std::string`.
- Removed non-working *One Bullet Mags*.

### Documentation
- Updated `mod.toml` and `README.md` with the categorized 254-effect catalog.

## [0.16.0] - 2026-12-24

### Added
- **Pre-upscale Vulkan post-processing shader pipeline** (upgrading to PengVIn Mod ABI `1.4`).
- **25 Vulkan screen shader effects:** *4K RTX Realistic ENB Simulator*, *Anti-Portrait Mode*, *BLOOOOOM*, *Creepypasta Mode*, *Deep Fried*, *DVD Screensaver*, *Flip Screen*, *FuuF*, *Hyper LSD Mode*, *"It's easier to aim", they said*, *Literal Tunnel Vision*, *Low Res Gaming*, *LSD Trip*, *Mirrored*, *Negative*, *Night Vision*, *No Signal*, *Noire*, *Pink*, *Piss Filter*, *Portrait Mode*, *Real VR Experience*, *ScreercS*, *Very Low Res Gaming*, and *Virtual Boy*.

### Fixed
- *Ghost Vehicles*: Made vehicles translucent without turning drivers and passengers invisible.
- *Trigger Happy*: Fixed repeated aim-cancel loop so weapons actually fire.
- Removed non-working *Empty Magazine*.

### Documentation
- Rewrote `README.md` into a concise, categorized effect reference.

## [0.15.2] - 2026-12-23

### Changed
- Updated author credit to `Ghostdudes / Ember` across manifests and notices.

## [0.15.1] - 2026-12-23

### Added
- **PengVIn Actions hotkey integration** for binding Chaos toggles, menus, and effect list shortcuts via PengVIn's hotkey system.
- **Persistent storage & asset staging:** Stored `ChaosVI.ini`, pack settings, and workshop packs in `host.data_dir` with self-contained embedded asset staging.
- **Community & CI checks:** Pinned Rust toolchain `1.100.1` (`rust-toolchain.toml`), enforced `GLIBC <= 2.38`, verified single `pengvin_mod_entry` export, checked `enabled = false` default, and updated `Cargo.toml` lints.

### Fixed
- **Pause & cutscene safety:**
  - Paused main chaos timer and active effect timers while navigating the pause menu or map.
  - Guarded cutscene-breaking actions, transition states, and mission entities to prevent cutscene softlocks.
  - Applied atomic vehicle presets in *Random Upgrade* to eliminate null-pointer crashes while still upgrading/lifting mission NPC vehicles.
- **Effect fixes:** Fixed *Autorun* (`INPUT_SPRINT`), *Brake Failure*, *Earthquake* shake intensity, *Empty Magazine*, *Extreme Wind*, *First Person* (camera lock + saved view restore), *Ghost Vehicles* (symmetric no-collision), *Musical Chairs* (one-time swap without seat lock), *Need for Speed* (HUD overlay with speed and timer), *One Punch Peds*, *Predator Attack* (animals flee or hunt NPCs after ending), *Ragdoll* (organic stand-up delay + stuck fallback), *Recoil Chaos*, *Stuck Handbrake*, and *Trigger Happy*.
- Removed non-working *Thermal Vision* and *Windowless Traffic*.

## [0.15.0] - 2026-12-23

### Added
- **ChaosModV Classics effect pack** (initial set), including *Flapping Doors*, *Flapping Traffic Doors*, *Unlatched Doors*, *Ghostly*, *Ghost Vehicles*, *Invisible Traffic*, *Kill Traffic Engines*, *Need for Speed*, *No Health Regen*, *One Punch Peds*, *Predator Attack*, *Recoil Chaos*, *Freeze Clock*, *Explosive Ammo*, *Everyone Jumps*, *Weather Roulette*, *Honk Loop*, *Erratic Drivers*, and *Vehicle Power Boost*.
- **Lua API additions:** `chaos.release()`, `chaos.drawRect()`, `chaos.drawText()`, and `GRAPHICS.SET_SEETHROUGH`.

### Fixed
- Resolved crashes and gameplay issues across *Ignored by Everyone*, *Spawn Tanks* (cleanup on death/safety guard), *Autorun*, *Brake Failure*, *Stuck Handbrake*, *Forced Aim*, *Extreme Wind*, *Dance Party*, *Earthquake*, *Musical Chairs*, *Superhot*, *Traffic Magnet*, *Lights Out*, *Trigger Happy*, *Ragdoll*, *Vehicle Rain*, *Big Head Mode*, and *Grenade Launchers For Everyone* (normal ammo, fight-only AI).

## [0.14.10] - 2026-12-23

### Added
- **Native Linux PengVIn Mod ABI v1 port** of Chaos VI (`libchaos_vi.so`), featuring 128 Lua effects in the base `Chaos VI` pack, 6,829 native bindings (`data/lua_natives.inc`), `miniaudio` + `stb_vorbis` sound playback, and Lua 5.4.7 compiled as C++17 for safe exception unwinding.
- **Host network-namespace bridge (`chaos-vi-bridge`):** Relays OBS Game Capture (`@/com/obsproject/vkcapture`), OBS Browser Source ballot (`http://127.0.0.1:9091`), Twitch IRC chat voting, and remote **Owncast** chat voting (`POST /api/chat/register` + WebSocket via `CONNECT_ONLY` libcurl upgrade, optional `HAS_ADMIN_ACCESS` token) across PengVIn's isolated network namespace.
- **Stability & UX customizations:** Mission Fail / Loading Safety Guard, Cutscene Teleport Guard, and custom Chaos VI splash screen.
- **CI/CD:** Automated GitHub Actions release workflow building `chaos-vi-linux-x86_64.tar.gz` and `.sha256` on `v*` tags.
