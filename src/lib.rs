//! Chaos VI by Ghostdudes — native PengVIn Linux Mod ABI v1 port.

use std::fs::{self, DirBuilder};
use std::io;
use std::os::unix::fs::{DirBuilderExt, MetadataExt, PermissionsExt};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};

include!(concat!(env!("OUT_DIR"), "/shipped_effects.rs"));
const EMBEDDED_BRIDGE: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/chaos-vi-bridge"));

static BRIDGE_DIR_SEQ: AtomicU64 = AtomicU64::new(0);

unsafe extern "C" {
    fn geteuid() -> u32;
}

fn current_euid() -> u32 {
    unsafe { geteuid() }
}

fn resolve_private_base_dir(xdg_runtime_dir: Option<&str>, fallback_tmp: &Path) -> PathBuf {
    let uid = current_euid();
    if let Some(xdg) = xdg_runtime_dir.filter(|s| !s.is_empty()) {
        let candidate = Path::new(xdg);
        if let Ok(meta) = fs::symlink_metadata(candidate) {
            if !meta.file_type().is_symlink() && meta.is_dir() && meta.uid() == uid {
                return candidate.to_path_buf();
            }
        }
    }
    fallback_tmp.to_path_buf()
}

fn create_private_bridge_dir_in(base: &Path) -> io::Result<PathBuf> {
    let uid = current_euid();
    let pid = std::process::id();
    for _ in 0..64 {
        let seq = BRIDGE_DIR_SEQ.fetch_add(1, Ordering::Relaxed);
        let nanos = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map_or(0u128, |d| d.as_nanos()) as u32;
        let candidate = base.join(format!("cvb-{pid:x}-{seq:x}-{nanos:08x}"));
        match DirBuilder::new().mode(0o700).create(&candidate) {
            Ok(()) => {
                let meta = fs::symlink_metadata(&candidate)?;
                if meta.file_type().is_symlink() || !meta.is_dir() || meta.uid() != uid {
                    let _ = fs::remove_dir_all(&candidate);
                    return Err(io::Error::other("created bridge directory failed ownership check"));
                }
                if (meta.permissions().mode() & 0o777) != 0o700 {
                    fs::set_permissions(&candidate, fs::Permissions::from_mode(0o700))?;
                }
                return Ok(candidate);
            }
            Err(e) if e.kind() == io::ErrorKind::AlreadyExists => continue,
            Err(e) => return Err(e),
        }
    }
    Err(io::Error::new(
        io::ErrorKind::AlreadyExists,
        "failed to allocate unique private bridge directory",
    ))
}

#[cfg(not(test))]
fn create_private_bridge_dir() -> io::Result<PathBuf> {
    let xdg = std::env::var("XDG_RUNTIME_DIR").ok();
    let tmp = std::env::temp_dir();
    let base = resolve_private_base_dir(xdg.as_deref(), &tmp);
    create_private_bridge_dir_in(&base)
}

#[cfg(not(test))]
fn vkcapture_env_enabled() -> bool {
    matches!(
        std::env::var("OBS_VKCAPTURE").ok().as_deref(),
        Some(v) if !v.is_empty() && v != "0" && !v.eq_ignore_ascii_case("false")
    )
}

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

fn resolve_fallback_mod_dir(home: &str, mod_id: &str) -> PathBuf {
    let trimmed = mod_id.trim();
    let safe_id = if !trimmed.is_empty()
        && !trimmed.contains('/')
        && !trimmed.contains('\\')
        && !trimmed.contains('\0')
        && trimmed != "."
        && trimmed != ".."
    {
        trimmed
    } else {
        "chaos-vi"
    };
    PathBuf::from(home).join(".local/share/PengVIn/mods").join(safe_id)
}

#[cfg(not(test))]
mod runtime {
    use std::ffi::{CString, c_char, c_int};
    use std::fs;
    use std::io::PipeWriter;
    use std::os::fd::AsFd;
    use std::path::{Path, PathBuf};
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::{Mutex, OnceLock};

    use pengvin_mod::actions::{ActionId, KeyChord};
    use pengvin_mod::input::{MOD_CTRL, Pad, VK_L};
    use pengvin_mod::overlay::Overlay;
    use pengvin_mod::programs::Started;
    use pengvin_mod::{Host, HostApi, LogLevel, NativeMod, declare_mod};

    use super::{
        create_private_bridge_dir, ensure_shipped_effects, resolve_bridge_binary,
        vkcapture_env_enabled,
    };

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
        fn chaos_bridge_register_ensure(
            cb: Option<unsafe extern "C" fn(vkcapture_wanted: c_int) -> *const c_char>,
        );
        fn chaos_bridge_start_game_relays(
            dir: *const c_char,
            vkcapture_wanted: c_int,
            http_port: c_int,
        );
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
        keepalive: Option<PipeWriter>,
        started: Option<Started>,
        dir_path: PathBuf,
        dir_cstr: CString,
    }

    impl Drop for BridgeGuard {
        fn drop(&mut self) {
            self.keepalive.take();
            self.started.take();
            let _ = fs::remove_dir_all(&self.dir_path);
        }
    }

    struct BridgeController {
        host: Host,
        mod_dir: PathBuf,
        data_dir: PathBuf,
        guard: Mutex<Option<BridgeGuard>>,
        shutting_down: AtomicBool,
    }

    static BRIDGE_CTRL: OnceLock<BridgeController> = OnceLock::new();

    struct ChaosViMod;

    unsafe extern "C" fn on_ensure_bridge(vkcapture_wanted: c_int) -> *const c_char {
        let Some(ctrl) = BRIDGE_CTRL.get() else {
            return std::ptr::null();
        };
        if ctrl.shutting_down.load(Ordering::Acquire) {
            return std::ptr::null();
        }
        let Ok(mut slot) = ctrl.guard.lock() else {
            return std::ptr::null();
        };
        if ctrl.shutting_down.load(Ordering::Acquire) {
            return std::ptr::null();
        }
        if slot.is_none() {
            *slot = start_network_bridge(
                ctrl.host,
                &ctrl.mod_dir,
                &ctrl.data_dir,
                vkcapture_wanted != 0,
            );
        }
        slot.as_ref()
            .map_or(std::ptr::null(), |g| g.dir_cstr.as_ptr())
    }

    fn resolve_dirs(host: Host) -> (PathBuf, PathBuf) {
        let mod_dir = {
            let s = host.mod_dir();
            if !s.is_empty() {
                PathBuf::from(s)
            } else {
                let home = std::env::var("HOME").unwrap_or_default();
                super::resolve_fallback_mod_dir(&home, host.mod_id())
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

    fn start_network_bridge(
        host: Host,
        mod_dir: &Path,
        data_dir: &Path,
        vkcapture_wanted: bool,
    ) -> Option<BridgeGuard> {
        let bridge_path = match create_private_bridge_dir() {
            Ok(p) => p,
            Err(why) => {
                log_line(
                    host,
                    LogLevel::Warn,
                    &format!("chaos-vi: failed to create private bridge directory: {why}"),
                );
                return None;
            }
        };
        let bridge_dir = bridge_path.to_string_lossy().into_owned();
        let Ok(dir_cstr) = CString::new(bridge_dir.as_str()) else {
            let _ = fs::remove_dir_all(&bridge_path);
            return None;
        };

        let helper_bin = match resolve_bridge_binary(mod_dir, data_dir) {
            Ok(p) => p,
            Err(why) => {
                log_line(
                    host,
                    LogLevel::Warn,
                    &format!("chaos-vi: failed to stage host network bridge: {why}"),
                );
                let _ = fs::remove_dir_all(&bridge_path);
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
            let _ = fs::remove_dir_all(&bridge_path);
            return None;
        };

        let started = if vkcapture_wanted {
            host.programs()
                .start(&[&helper_str, &bridge_dir, "--vkcapture"], Some(rx.as_fd()), 0, true)
        } else {
            host.programs()
                .start(&[&helper_str, &bridge_dir], Some(rx.as_fd()), 0, true)
        };
        let started = match started {
            Ok(s) => s,
            Err(why) => {
                log_line(
                    host,
                    LogLevel::Warn,
                    &format!(
                        "chaos-vi: failed to start host network bridge ({helper_str}): {why}"
                    ),
                );
                let _ = fs::remove_dir_all(&bridge_path);
                return None;
            }
        };
        drop(rx);

        unsafe {
            chaos_bridge_start_game_relays(dir_cstr.as_ptr(), if vkcapture_wanted { 1 } else { 0 }, 0);
        }
        log_line(
            host,
            LogLevel::Info,
            &format!(
                "chaos-vi: host bridge started on demand (pid={}, vkcapture={})",
                started.pid, vkcapture_wanted
            ),
        );
        Some(BridgeGuard {
            keepalive: Some(tx),
            started: Some(started),
            dir_path: bridge_path,
            dir_cstr,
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
            let _ = BRIDGE_CTRL.set(BridgeController {
                host,
                mod_dir,
                data_dir,
                guard: Mutex::new(None),
                shutting_down: AtomicBool::new(false),
            });
            unsafe { chaos_bridge_register_ensure(Some(on_ensure_bridge)) };
            if vkcapture_env_enabled() {
                unsafe { on_ensure_bridge(1) };
            }
            let ok = unsafe { vh_pengvin_init(host.raw()) };
            if !ok {
                return Err("vh_pengvin_init failed".to_owned());
            }
            Ok(Self)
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
            unsafe {
                vh_pengvin_shutdown();
                chaos_bridge_register_ensure(None);
            }
            if let Some(ctrl) = BRIDGE_CTRL.get() {
                ctrl.shutting_down.store(true, Ordering::Release);
                if let Ok(mut guard) = ctrl.guard.lock() {
                    guard.take();
                }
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

    #[test]
    fn private_bridge_dir_uses_0700_and_rejects_untrusted_xdg_fallback() {
        let tmp = TempDir::new("priv-dir");
        let xdg = tmp.0.join("xdg");
        let fallback = tmp.0.join("fallback");
        fs::create_dir_all(&xdg).unwrap();
        fs::create_dir_all(&fallback).unwrap();

        // Valid XDG dir -> resolves to xdg and creates unique 0700 child owned by us.
        let resolved_xdg = resolve_private_base_dir(xdg.to_str(), &fallback);
        assert_eq!(resolved_xdg, xdg);
        let d1 = create_private_bridge_dir_in(&resolved_xdg).unwrap();
        let d2 = create_private_bridge_dir_in(&resolved_xdg).unwrap();
        assert_ne!(d1, d2);
        let meta1 = fs::symlink_metadata(&d1).unwrap();
        assert!(meta1.is_dir());
        assert!(!meta1.file_type().is_symlink());
        assert_eq!(meta1.uid(), current_euid());
        assert_eq!(meta1.permissions().mode() & 0o777, 0o700);

        // Unset XDG or symlink XDG -> safely falls back without fixed path collision.
        assert_eq!(resolve_private_base_dir(None, &fallback), fallback);
        let sym_xdg = tmp.0.join("sym-xdg");
        std::os::unix::fs::symlink(&xdg, &sym_xdg).unwrap();
        assert_eq!(
            resolve_private_base_dir(sym_xdg.to_str(), &fallback),
            fallback
        );
        let d3 = create_private_bridge_dir_in(&fallback).unwrap();
        assert_ne!(d3.file_name().unwrap(), "pengvin-chaos-bridge");
        assert_eq!(
            fs::symlink_metadata(&d3).unwrap().permissions().mode() & 0o777,
            0o700
        );
    }

    #[test]
    fn bridge_proxy_enforces_ctrl_and_allowlist() {
        use std::io::{Read, Write};
        use std::os::unix::net::UnixStream;
        use std::process::{Command, Stdio};
        use std::time::{Duration, Instant};

        let tmp = TempDir::new("bp");
        let bin_path = tmp.0.join("bridge");
        fs::write(&bin_path, EMBEDDED_BRIDGE).unwrap();
        fs::set_permissions(&bin_path, fs::Permissions::from_mode(0o700)).unwrap();

        let bridge_dir = create_private_bridge_dir_in(&tmp.0).unwrap();
        let mut child = Command::new(&bin_path)
            .arg(&bridge_dir)
            .stdin(Stdio::piped())
            .stdout(Stdio::null())
            .stderr(Stdio::null())
            .spawn()
            .unwrap();

        let ctrl_sock = bridge_dir.join("ctrl.sock");
        let deadline = Instant::now() + Duration::from_secs(3);
        while !ctrl_sock.exists() {
            assert!(Instant::now() < deadline, "ctrl.sock did not appear");
            std::thread::sleep(Duration::from_millis(20));
        }

        // Unrequested listeners must NOT exist on startup.
        assert!(!bridge_dir.join("proxy.sock").exists());
        assert!(!bridge_dir.join("twitch.sock").exists());
        assert!(!bridge_dir.join("vkcapture.sock").exists());

        let send_ctrl = |cmd: &str| {
            let mut s = UnixStream::connect(&ctrl_sock).unwrap();
            s.write_all(cmd.as_bytes()).unwrap();
            let mut out = String::new();
            s.read_to_string(&mut out).unwrap();
            out
        };

        assert_eq!(send_ctrl("PROXY 1 - 0\n"), "OK\n");
        let proxy_sock = bridge_dir.join("proxy.sock");
        let p_deadline = Instant::now() + Duration::from_secs(2);
        while !proxy_sock.exists() {
            assert!(Instant::now() < p_deadline, "proxy.sock did not appear");
            std::thread::sleep(Duration::from_millis(10));
        }
        assert_eq!(
            fs::symlink_metadata(&proxy_sock).unwrap().permissions().mode() & 0o777,
            0o600
        );

        let try_connect = |target: &str| {
            let mut s = UnixStream::connect(&proxy_sock).unwrap();
            s.write_all(format!("CONNECT {target} HTTP/1.1\r\nHost: {target}\r\n\r\n").as_bytes())
                .unwrap();
            let mut buf = [0u8; 256];
            let n = s.read(&mut buf).unwrap();
            String::from_utf8_lossy(&buf[..n]).into_owned()
        };

        // Arbitrary hosts, private IPs when not configured, and non-443 GitHub ports must be denied.
        assert!(try_connect("example.com:443").starts_with("HTTP/1.1 403"));
        assert!(try_connect("127.0.0.1:8080").starts_with("HTTP/1.1 403"));
        assert!(try_connect("api.github.com:80").starts_with("HTTP/1.1 403"));

        // Configuring Owncast host+port permits only that exact host+port.
        assert_eq!(send_ctrl("PROXY 1 127.0.0.1 8080\n"), "OK\n");
        assert!(try_connect("127.0.0.1:9999").starts_with("HTTP/1.1 403"));

        // Disabling proxy unlinks proxy.sock cleanly.
        assert_eq!(send_ctrl("PROXY 0 - 0\n"), "OK\n");
        let u_deadline = Instant::now() + Duration::from_secs(2);
        while proxy_sock.exists() {
            assert!(Instant::now() < u_deadline, "proxy.sock did not unlink");
            std::thread::sleep(Duration::from_millis(10));
        }

        // Custom overlay HTTP port range (1024-65535, not only 9091-9093) works on demand.
        assert_eq!(send_ctrl("HTTP 80\n"), "ERR\n");
        let free_port = {
            let l = std::net::TcpListener::bind("127.0.0.1:0").unwrap();
            l.local_addr().unwrap().port()
        };
        assert_eq!(send_ctrl(&format!("HTTP {free_port}\n")), "OK\n");
        let h_deadline = Instant::now() + Duration::from_secs(2);
        while std::net::TcpStream::connect(("127.0.0.1", free_port)).is_err() {
            assert!(Instant::now() < h_deadline, "HTTP custom port did not bind");
            std::thread::sleep(Duration::from_millis(10));
        }
        assert_eq!(send_ctrl("HTTP 0\n"), "OK\n");
        let h_close_deadline = Instant::now() + Duration::from_secs(2);
        while std::net::TcpStream::connect(("127.0.0.1", free_port)).is_ok() {
            assert!(Instant::now() < h_close_deadline, "HTTP custom port did not unbind");
            std::thread::sleep(Duration::from_millis(10));
        }

        // Closing keepalive pipe stops bridge and unlinks ctrl.sock.
        drop(child.stdin.take());
        let status = child.wait().unwrap();
        assert!(status.success());
        assert!(!ctrl_sock.exists());
    }

    #[test]
    fn fallback_mod_dir_honors_safe_host_mod_id() {
        assert_eq!(
            resolve_fallback_mod_dir("/home/tester", "chaos-vi-dev"),
            PathBuf::from("/home/tester/.local/share/PengVIn/mods/chaos-vi-dev")
        );
        assert_eq!(
            resolve_fallback_mod_dir("/home/tester", ""),
            PathBuf::from("/home/tester/.local/share/PengVIn/mods/chaos-vi")
        );
        assert_eq!(
            resolve_fallback_mod_dir("/home/tester", "../escape"),
            PathBuf::from("/home/tester/.local/share/PengVIn/mods/chaos-vi")
        );
    }
}
