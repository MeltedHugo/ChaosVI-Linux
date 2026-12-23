# Chaos VI Linux Port

A native Linux port of **Chaos VI** (originally by **Ghostdudes**), with custom stability guards, host network/OBS bridging, and streaming enhancements.

## Features

- **148 Lua 5.4.7 Chaos Effects** (120 built-in `Chaos VI` effects + 28 in `ChaosModV Classics`, including Need for Speed, Explosive Ammo, Ghost Vehicles, Predator Attack, Weather Roulette, Flapping Doors, Brake Failure, Stuck Handbrake, Autorun, Lights Out, and more) across Meta, Peds, Player, Props, Teleport, Time, Vehicles, Weather, and World categories, with 6,831 natives exposed to Lua.
- **Native PengVIn Mod ABI v1** (`libchaos_vi.so`) — renders the countdown bar, active effects list, splash screen, and in-game menu directly via PengVIn's Vulkan overlay.
- **Host Network & OBS Bridge (`chaos-vi-bridge`)** — runs outside PengVIn's `CLONE_NEWNET` network sandbox (via PengVIn's `ProgramsApi` with `network = true`) to relay:
  - **OBS Game Capture (`obs-vkcapture`)** — forwards `@/com/obsproject/vkcapture` + Vulkan DMA-BUF file descriptors (`SCM_RIGHTS`) across the network namespace boundary.
  - **OBS Voting Ballot & `/vote` HTTP Server** — relays `http://127.0.0.1:9091` (and `9092`/`9093`) so OBS Browser Sources and external chat bridges work cleanly.
  - **Twitch IRC Voting** — relays `irc.chat.twitch.tv:6667` into Chaos VI's chat voting thread.
  - **Owncast Voting & Outbound Proxy (`proxy.sock`)** — exposes an HTTP `CONNECT` tunnel out of PengVIn's `CLONE_NEWNET` sandbox so Chaos VI can connect directly to remote VPS Owncast servers (over `wss://` WebSocket or `https://` Integration REST API), as well as Workshop/update checks.
- **Mission Fail / Loading Safety Guard** — automatically stops active effects, resets time scale/gravity, and pauses the Chaos timer during screen fades, loading screens, and player death (with a 2-second grace period on return to gameplay) to prevent infinite loading screens on mission retry.
- **Cutscene Teleport Guard** — blocks teleports during cutscenes, script camera transitions, and character switches to prevent mission softlocks.
- **Stream-Friendly Ballot Separation** — keeps the countdown bar and active effects on your game screen while hiding the voting ballot from your game and showing it only in OBS (`http://127.0.0.1:9091`, `520 × 400`).

## Default Controls

- **`Ctrl + L`** — Toggle Chaos Mode on/off
- **`Ctrl + .`** — Open Chaos VI menu
- **`Ctrl + ,`** — Open searchable Effect List
- *(Unbound by default)* — Pause / Resume Chaos, Trigger Random Effect

*(All five global hotkeys are registered with **PengVIn → Hotkeys** and can be rebound to any keyboard or gamepad chord there; existing `ChaosVI.ini` hotkey overrides migrate automatically as defaults. Individual per-effect keys can still be set in-game under **Chaos VI Settings → Hotkeys → Effect Hotkeys**.)*

## Quick Install (Prebuilt Release)

Download `chaos-vi-linux-x86_64.tar.gz` from the [GitHub Releases](https://github.com/MeltedHugo/ChaosVI-Linux/releases) page and extract it into your PengVIn mods folder:

```bash
mkdir -p ~/.local/share/PengVIn/mods
tar -xzf chaos-vi-linux-x86_64.tar.gz -C ~/.local/share/PengVIn/mods
```

*(Enable **Chaos VI** in PengVIn after extracting — packaged `mod.toml` files default to `enabled = false`. User settings (`ChaosVI.ini`), pack data, and Workshop downloads are stored in PengVIn's persistent mod data folder.)*

## Building & Installing from Source

### Prerequisites

- Rust toolchain (`cargo`, edition 2024)
- GCC / G++ (`cc`, `c++`) and `libcurl` development headers
- PengVIn Mod SDK & ViceHook SDK headers are vendored in `sdk/`

### Build & Install (One Command)

```bash
./install.sh            # release build + install to ~/.local/share/PengVIn/mods/chaos-vi
./install.sh --quick    # faster incremental dev build + install
./install.sh --lua-only # sync Lua effects & mod.toml without recompiling C++/Rust
```

*(Override the target directory with `PENGVIN_MOD_DIR=/path/to/mods/chaos-vi ./install.sh`.)*

### 4. OBS & Voting Setup (Optional)

- **Game Capture (`obs-vkcapture`):** Install `obs-vkcapture`, add a **Game Capture** source in OBS, and add `OBS_VKCAPTURE = "1"` under `[driver.env]` in `~/.config/PengVIn/config.toml`.
- **Voting Ballot Overlay:** Leave **Show Overlay** ON and **Show Votes On Screen** OFF in Chaos VI, enable **Twitch Voting**, **Owncast Voting**, or **TikTok Voting**, and add a Browser Source in OBS pointing to `http://127.0.0.1:9091` (`520 × 400`).
- **Owncast Voting (Remote VPS):**
  1. Open the Chaos VI menu (`Ctrl + .`) → **Voting**, turn on **Owncast Voting**, and set **Owncast URL** (e.g. `https://stream.example.com`).
  2. For public Owncast chat, leave **Owncast Token** blank — Chaos VI automatically registers a guest session (`POST /api/chat/register`) and reads live votes over WebSocket (`wss://<host>/ws`).
  3. If your Owncast server requires chat authentication (or you prefer polling the Integration API), paste an Integration Access Token (`HAS_ADMIN_ACCESS` from Owncast Admin → *Integrations → Access Tokens*) into **Owncast Token** (masked in the menu) or set `Chaos VI/Owncast Token=...` in `ChaosVI.ini` (inside PengVIn's mod data directory).

## Project Structure

- `src/lib.rs` — Rust PengVIn Mod ABI v1 entry point (`declare_mod!`) and host bridge lifecycle manager.
- `build.rs` — Compiles Lua 5.4.7 (as C++), `miniaudio` + `stb_vorbis`, `chaos_vi.cpp`, `vh_host.cpp`, and `bridge_game.cpp` into `libchaos_vi.so`.
- `port/` — Linux / PengVIn port layer, ViceHook host shim (`vh_host.cpp`), Win32/VK compatibility headers, Chaos VI core (`chaos_vi.cpp`), Owncast client (`owncast.inc`), Lua pack loader (`lua_packs.inc`), and network bridge (`chaos_vi_bridge.c`, `bridge_game.cpp`).
- `effects/` — Lua effect packs (`Chaos VI/` and `ChaosModV Classics/`).
- `data/` — native table (`lua_natives.inc`) and vehicle/ped/weapon/outfit catalog `.inc` tables.
- `vendor/` — Vendored Lua 5.4.7 (`lua/`) and audio library (`audio-lib/`).
- `sdk/` — Vendored PengVIn Mod SDK (`pengvin-mod/`) and Linux ViceHook headers (`vicehook/inc/`).
- `mod.toml` — PengVIn mod manifest (`network = true` required for `chaos-vi-bridge`).

## Credits

- **Chaos VI** originally created by **Ghostdudes**.
- Linux PengVIn port & customizations by **MeltEmber**.
- See `LICENSE` and `THIRD_PARTY_NOTICES.md` for third-party licenses.
