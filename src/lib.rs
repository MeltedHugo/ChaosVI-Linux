//! Chaos VI by Ghostdudes — native PengVIn Linux Mod ABI v1 port.

use std::ffi::{CString, c_char};
use std::io::PipeWriter;
use std::os::fd::AsFd;
use std::sync::Mutex;

use pengvin_mod::input::Pad;
use pengvin_mod::overlay::Overlay;
use pengvin_mod::programs::Started;
use pengvin_mod::{Host, HostApi, LogLevel, NativeMod, declare_mod};

unsafe extern "C" {
    fn vh_pengvin_init(host: *const HostApi) -> bool;
    fn vh_pengvin_tick(frame: u32, dt: f64, player_ready: bool);
    fn vh_pengvin_overlay(surface: *const Overlay);
    fn vh_pengvin_on_key(vk: u8, down: bool, repeats: u16, modifiers: u8) -> bool;
    fn vh_pengvin_on_mouse(buttons: u8, dx: i32, dy: i32, wheel: i32) -> bool;
    fn vh_pengvin_on_gamepad(slot: u32, connected: bool, pad: *mut Pad) -> u32;
    fn vh_pengvin_shutdown();
    fn chaos_bridge_start_game_relays(dir: *const c_char);
}

struct BridgeGuard {
    _keepalive: PipeWriter,
    _started: Started,
}

struct ChaosViMod {
    bridge: Mutex<Option<BridgeGuard>>,
}

fn start_network_bridge(host: Host) -> Option<BridgeGuard> {
    let runtime_dir = std::env::var("XDG_RUNTIME_DIR")
        .ok()
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "/tmp".to_owned());
    let bridge_dir = format!("{runtime_dir}/pengvin-chaos-bridge");
    let _ = std::fs::create_dir_all(&bridge_dir);

    let mod_dir_str = host.mod_dir();
    let mod_dir = if !mod_dir_str.is_empty() {
        std::path::PathBuf::from(mod_dir_str)
    } else {
        let home = std::env::var("HOME").unwrap_or_default();
        std::path::PathBuf::from(format!("{home}/.local/share/PengVIn/mods/chaos-vi"))
    };
    let helper_bin = mod_dir.join("chaos-vi-bridge");
    let helper_str = helper_bin.to_string_lossy().into_owned();

    let Ok((rx, tx)) = std::io::pipe() else {
        host.log(
            LogLevel::Warn,
            "chaos-vi: failed to create bridge keepalive pipe",
        );
        return None;
    };

    let started = match host
        .programs()
        .start(&[&helper_str, &bridge_dir], Some(rx.as_fd()), 0, true)
    {
        Ok(s) => s,
        Err(why) => {
            host.log(
                LogLevel::Warn,
                &format!(
                    "chaos-vi: failed to start host network bridge ({helper_str}): {why}"
                ),
            );
            return None;
        }
    };
    drop(rx);

    if let Ok(c_dir) = CString::new(bridge_dir.as_str()) {
        unsafe { chaos_bridge_start_game_relays(c_dir.as_ptr()) };
    }
    host.log(
        LogLevel::Info,
        &format!(
            "chaos-vi: host bridge started (pid={}, dir={bridge_dir})",
            started.pid
        ),
    );
    Some(BridgeGuard {
        _keepalive: tx,
        _started: started,
    })
}

impl NativeMod for ChaosViMod {
    const HAS_OVERLAY: bool = true;
    const HAS_KEY_LISTENER: bool = true;
    const HAS_MOUSE_LISTENER: bool = true;
    const HAS_GAMEPAD_LISTENER: bool = true;

    fn init(host: Host) -> Result<Self, String> {
        let bridge = start_network_bridge(host);
        let ok = unsafe { vh_pengvin_init(host.raw()) };
        if !ok {
            return Err("vh_pengvin_init failed".to_owned());
        }
        Ok(Self {
            bridge: Mutex::new(bridge),
        })
    }

    fn tick(&self, frame: u32, dt: f64, player_ready: bool) {
        unsafe { vh_pengvin_tick(frame, dt, player_ready) };
    }

    fn overlay(&self, surface: &Overlay) {
        unsafe { vh_pengvin_overlay(surface as *const Overlay) };
    }

    fn on_key(&self, vk: u8, down: bool, repeats: u16, modifiers: u8) -> bool {
        unsafe { vh_pengvin_on_key(vk, down, repeats, modifiers) }
    }

    fn on_mouse(&self, buttons: u8, dx: i32, dy: i32, wheel: i32) -> bool {
        unsafe { vh_pengvin_on_mouse(buttons, dx, dy, wheel) }
    }

    fn on_gamepad(&self, slot: u32, connected: bool, pad: &mut Pad) -> u32 {
        unsafe { vh_pengvin_on_gamepad(slot, connected, pad as *mut Pad) }
    }

    fn shutdown(&self) {
        unsafe { vh_pengvin_shutdown() };
        if let Ok(mut guard) = self.bridge.lock() {
            guard.take();
        }
    }
}

declare_mod!(ChaosViMod);
