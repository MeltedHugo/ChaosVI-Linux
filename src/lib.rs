//! Chaos VI by Ghostdudes — native PengVIn Linux Mod ABI v1 port.

use std::fs;
use std::io;
use std::os::unix::fs::PermissionsExt;
use std::path::{Path, PathBuf};

include!(concat!(env!("OUT_DIR"), "/shipped_effects.rs"));
const EMBEDDED_BRIDGE: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/chaos-vi-bridge"));

fn sync_file_if_changed(path: &Path, bytes: &[u8], mode: Option<u32>) -> io::Result<bool> {
    if let Some(parent) = path.parent() {
        fs::create_dir_all(parent)?;
    }
    match path.symlink_metadata() {
        Ok(meta) if meta.file_type().is_symlink() => {
            return Err(io::Error::other(format!(
                "refusing to write through symlink: {}",
                path.display()
            )));
        }
        Ok(meta) if meta.is_file() && meta.len() == bytes.len() as u64 => {
            if fs::read(path)? == bytes {
                if let Some(m) = mode {
                    let cur = meta.permissions().mode() & 0o7777;
                    if cur != m {
                        fs::set_permissions(path, fs::Permissions::from_mode(m))?;
                    }
                }
                return Ok(false);
            }
        }
        Ok(_) => {}
        Err(e) if e.kind() == io::ErrorKind::NotFound => {}
        Err(e) => return Err(e),
    }

    let file_name = path
        .file_name()
        .ok_or_else(|| io::Error::other("missing file name"))?
        .to_os_string();
    let mut tmp_name = file_name;
    tmp_name.push(".new");
    let tmp = path.with_file_name(tmp_name);
    match fs::remove_file(&tmp) {
        Err(e) if e.kind() != io::ErrorKind::NotFound => return Err(e),
        _ => {}
    }
    fs::write(&tmp, bytes)?;
    if let Some(m) = mode {
        fs::set_permissions(&tmp, fs::Permissions::from_mode(m))?;
    }
    if let Err(e) = fs::rename(&tmp, path) {
        let _ = fs::remove_file(&tmp);
        return Err(e);
    }
    Ok(true)
}

fn prune_shipped_pack_extras(root: &Path, pack: &str, shipped_set: &[&str]) -> io::Result<()> {
    let dir = root.join(pack);
    if !dir.is_dir() {
        return Ok(());
    }
    for entry in fs::read_dir(&dir)? {
        let entry = entry?;
        let path = entry.path();
        if path.is_file() {
            if let Ok(rel) = path.strip_prefix(root) {
                let rel_str = rel.to_string_lossy().replace('\\', "/");
                if !shipped_set.iter().any(|s| *s == rel_str) {
                    let _ = fs::remove_file(&path);
                }
            }
        }
    }
    Ok(())
}

fn ensure_shipped_effects(mod_dir: &Path, data_dir: &Path) -> io::Result<usize> {
    let root = data_dir.join("ChaosVI/effects");
    let _ = fs::remove_dir_all(root.join("Chaos VI"));
    let _ = fs::remove_dir_all(root.join("ChaosModV Classics"));

    if mod_dir.join("ChaosVI/effects/ChaosVI Originals").is_dir() {
        let _ = fs::remove_dir_all(mod_dir.join("ChaosVI/effects/Chaos VI"));
        let _ = fs::remove_dir_all(mod_dir.join("ChaosVI/effects/ChaosModV Classics"));
        return Ok(0);
    }

    let mut written = 0;
    let mut rels = Vec::with_capacity(SHIPPED_EFFECTS.len());
    for (rel, bytes) in SHIPPED_EFFECTS {
        rels.push(*rel);
        if sync_file_if_changed(&root.join(rel), bytes, None)? {
            written += 1;
        }
    }
    for pack in ["ChaosVI Originals", "Chaos"] {
        let _ = prune_shipped_pack_extras(&root, pack, &rels);
    }
    Ok(written)
}

fn resolve_bridge_binary(mod_dir: &Path, data_dir: &Path) -> io::Result<PathBuf> {
    let in_mod = mod_dir.join("chaos-vi-bridge");
    if in_mod.is_file() {
        return Ok(in_mod);
    }
    let in_data = data_dir.join("chaos-vi-bridge");
    sync_file_if_changed(&in_data, EMBEDDED_BRIDGE, Some(0o755))?;
    Ok(in_data)
}

#[cfg(not(test))]
mod runtime {
    use std::ffi::{CString, c_char};
    use std::fs;
    use std::io::PipeWriter;
    use std::os::fd::AsFd;
    use std::path::{Path, PathBuf};
    use std::sync::Mutex;

    use pengvin_mod::actions::{ActionId, KeyChord};
    use pengvin_mod::input::{MOD_CTRL, Pad, VK_L};
    use pengvin_mod::overlay::Overlay;
    use pengvin_mod::programs::Started;
    use pengvin_mod::{Host, HostApi, LogLevel, NativeMod, declare_mod};

    use super::{ensure_shipped_effects, resolve_bridge_binary};

    const ACT_CHAOS: usize = 0;
    const ACT_MENU: usize = 1;
    const ACT_LIST: usize = 2;
    const ACT_PAUSE: usize = 3;
    const ACT_RANDOM: usize = 4;
    const ACT_COUNT: usize = 5;

    unsafe extern "C" {
        fn vh_pengvin_init(host: *const HostApi) -> bool;
        fn vh_pengvin_tick(frame: u32, dt: f64, player_ready: bool);
        fn vh_pengvin_overlay(surface: *const Overlay);
        fn vh_pengvin_on_key(vk: u8, down: bool, repeats: u16, modifiers: u8) -> bool;
        fn vh_pengvin_on_mouse(buttons: u8, dx: i32, dy: i32, wheel: i32) -> bool;
        fn vh_pengvin_on_gamepad(slot: u32, connected: bool, pad: *mut Pad) -> u32;
        fn vh_pengvin_shutdown();
        fn chaos_bridge_start_game_relays(dir: *const c_char);
        fn chaos_default_hotkeys(vks: *mut u8, mods: *mut u8);
        fn chaos_set_action_ids(
            toggle_chaos: u32,
            toggle_menu: u32,
            toggle_list: u32,
            pause_chaos: u32,
            random_fx: u32,
        );
        fn chaos_trigger_action(slot: u32);
        fn chaos_format_timestamp(out: *mut u8, cap: usize) -> usize;
    }

    fn log_line(host: Host, level: LogLevel, msg: &str) {
        let mut buf = [0u8; 32];
        let n = unsafe { chaos_format_timestamp(buf.as_mut_ptr(), buf.len()) };
        let prefix = std::str::from_utf8(&buf[..n.min(buf.len())]).unwrap_or("");
        host.log(level, &format!("{prefix}{msg}"));
    }

    unsafe extern "C" fn on_action_trigger(user: usize, _id: ActionId) {
        if user < ACT_COUNT {
            unsafe { chaos_trigger_action(user as u32) };
        }
    }

    struct BridgeGuard {
        _keepalive: PipeWriter,
        _started: Started,
    }

    struct ChaosViMod {
        bridge: Mutex<Option<BridgeGuard>>,
    }

    fn resolve_dirs(host: Host) -> (PathBuf, PathBuf) {
        let mod_dir = {
            let s = host.mod_dir();
            if !s.is_empty() {
                PathBuf::from(s)
            } else {
                let home = std::env::var("HOME").unwrap_or_default();
                PathBuf::from(format!("{home}/.local/share/PengVIn/mods/chaos-vi"))
            }
        };
        let data_dir = {
            let s = host.data_dir();
            if !s.is_empty() {
                PathBuf::from(s)
            } else {
                mod_dir.clone()
            }
        };
        (mod_dir, data_dir)
    }

    fn start_network_bridge(host: Host, mod_dir: &Path, data_dir: &Path) -> Option<BridgeGuard> {
        let runtime_dir = std::env::var("XDG_RUNTIME_DIR")
            .ok()
            .filter(|s| !s.is_empty())
            .unwrap_or_else(|| "/tmp".to_owned());
        let bridge_dir = format!("{runtime_dir}/pengvin-chaos-bridge");
        let _ = fs::create_dir_all(&bridge_dir);

        let helper_bin = match resolve_bridge_binary(mod_dir, data_dir) {
            Ok(p) => p,
            Err(why) => {
                log_line(
                    host,
                    LogLevel::Warn,
                    &format!("chaos-vi: failed to stage host network bridge: {why}"),
                );
                return None;
            }
        };
        let helper_str = helper_bin.to_string_lossy().into_owned();

        let Ok((rx, tx)) = std::io::pipe() else {
            log_line(
                host,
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
                log_line(
                    host,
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
        log_line(
            host,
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
            let (mod_dir, data_dir) = resolve_dirs(host);
            if let Err(why) = ensure_shipped_effects(&mod_dir, &data_dir) {
                log_line(
                    host,
                    LogLevel::Warn,
                    &format!("chaos-vi: failed to stage shipped Lua effects: {why}"),
                );
            }
            let bridge = start_network_bridge(host, &mod_dir, &data_dir);
            let ok = unsafe { vh_pengvin_init(host.raw()) };
            if !ok {
                return Err("vh_pengvin_init failed".to_owned());
            }
            Ok(Self {
                bridge: Mutex::new(bridge),
            })
        }

        fn register(&self, host: Host) -> Result<(), String> {
            let mut vks = [VK_L, 0xBE, 0xBC, 0, 0];
            let mut mods = [MOD_CTRL, MOD_CTRL, MOD_CTRL, 0, 0];
            unsafe { chaos_default_hotkeys(vks.as_mut_ptr(), mods.as_mut_ptr()) };

            let defs = [
                (
                    ACT_CHAOS,
                    "toggle_chaos",
                    "Toggle Chaos Mode",
                    "Starts or stops Chaos VI random effects.",
                ),
                (
                    ACT_MENU,
                    "toggle_menu",
                    "Chaos VI Menu",
                    "Opens or closes the Chaos VI settings menu.",
                ),
                (
                    ACT_LIST,
                    "toggle_list",
                    "Chaos VI Effect List",
                    "Opens or closes the searchable Chaos VI effect list.",
                ),
                (
                    ACT_PAUSE,
                    "pause_chaos",
                    "Pause / Resume Chaos",
                    "Pauses or resumes active Chaos effects and countdown timers.",
                ),
                (
                    ACT_RANDOM,
                    "random_effect",
                    "Trigger Random Effect",
                    "Starts a random weighted Chaos VI effect immediately.",
                ),
            ];
            let mut ids = [0u32; ACT_COUNT];
            let actions = host.actions();
            for (slot, id, label, desc) in defs {
                ids[slot] = actions
                    .action(id, label)
                    .description(desc)
                    .default_key(KeyChord::new(vks[slot], mods[slot]))
                    .consume(false)
                    .on_trigger(on_action_trigger, slot)
                    .unwrap_or(0);
            }
            unsafe {
                chaos_set_action_ids(ids[0], ids[1], ids[2], ids[3], ids[4]);
            }
            Ok(())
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
}

#[cfg(test)]
mod tests {
    use super::*;

    struct TempDir(PathBuf);

    impl TempDir {
        fn new(name: &str) -> Self {
            let path = std::env::temp_dir().join(format!(
                "chaos-vi-test-{name}-{}-{}",
                std::process::id(),
                std::time::SystemTime::now()
                    .duration_since(std::time::UNIX_EPOCH)
                    .map_or(0, |d| d.as_nanos())
            ));
            let _ = fs::remove_dir_all(&path);
            fs::create_dir_all(&path).unwrap();
            Self(path)
        }
    }

    impl Drop for TempDir {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    #[test]
    fn embedded_assets_are_present() {
        assert!(EMBEDDED_BRIDGE.starts_with(b"\x7fELF"));
        assert!(SHIPPED_EFFECTS.len() > 140);
        assert!(
            SHIPPED_EFFECTS
                .iter()
                .any(|(p, _)| *p == "ChaosVI Originals/pack.json")
        );
        assert!(
            SHIPPED_EFFECTS
                .iter()
                .any(|(p, _)| *p == "Chaos/pack.json")
        );
    }

    #[test]
    fn shipped_effects_unpack_only_when_missing_from_mod_dir() {
        let tmp = TempDir::new("effects");
        let mod_dir = tmp.0.join("mod");
        let data_dir = tmp.0.join("data");

        let written = ensure_shipped_effects(&mod_dir, &data_dir).unwrap();
        assert_eq!(written, SHIPPED_EFFECTS.len());
        assert!(data_dir.join("ChaosVI/effects/ChaosVI Originals/pack.json").is_file());
        assert_eq!(ensure_shipped_effects(&mod_dir, &data_dir).unwrap(), 0);

        // Legacy pack folders and stale shipped Lua files are cleaned up without touching user packs.
        let legacy1 = data_dir.join("ChaosVI/effects/Chaos VI");
        let legacy2 = data_dir.join("ChaosVI/effects/ChaosModV Classics");
        let stale = data_dir.join("ChaosVI/effects/Chaos/create_radar_blip.lua");
        fs::create_dir_all(&legacy1).unwrap();
        fs::create_dir_all(&legacy2).unwrap();
        fs::write(&stale, "-- old").unwrap();
        let _ = ensure_shipped_effects(&mod_dir, &data_dir).unwrap();
        assert!(!legacy1.exists());
        assert!(!legacy2.exists());
        assert!(!stale.exists());

        // User-added packs in data_dir stay intact.
        let custom = data_dir.join("ChaosVI/effects/CustomPack/test.lua");
        fs::create_dir_all(custom.parent().unwrap()).unwrap();
        fs::write(&custom, "-- user").unwrap();
        assert_eq!(ensure_shipped_effects(&mod_dir, &data_dir).unwrap(), 0);
        assert_eq!(fs::read_to_string(&custom).unwrap(), "-- user");
    }

    #[test]
    fn bridge_resolves_to_data_dir_when_not_in_mod_dir() {
        let tmp = TempDir::new("bridge");
        let mod_dir = tmp.0.join("mod");
        let data_dir = tmp.0.join("data");
        fs::create_dir_all(&mod_dir).unwrap();

        let p = resolve_bridge_binary(&mod_dir, &data_dir).unwrap();
        assert_eq!(p, data_dir.join("chaos-vi-bridge"));
        assert!(p.is_file());
        assert_eq!(
            fs::metadata(&p).unwrap().permissions().mode() & 0o777,
            0o755
        );
    }
}
