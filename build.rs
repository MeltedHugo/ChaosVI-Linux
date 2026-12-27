use std::env;
use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};

const LUA_SOURCES: &[&str] = &[
    "lapi", "lcode", "lctype", "ldebug", "ldo", "ldump", "lfunc", "lgc", "llex", "lmem",
    "lobject", "lopcodes", "lparser", "lstate", "lstring", "ltable", "ltm", "lundump", "lvm",
    "lzio", "lauxlib", "lbaselib", "lcorolib", "lmathlib", "lstrlib", "ltablib", "lutf8lib",
];

fn cpp_build(root: &Path, std_ver: &str) -> cc::Build {
    let mut b = cc::Build::new();
    b.cpp(true)
        .std(std_ver)
        .opt_level(2)
        .debug(false)
        .cargo_metadata(false)
        .include(root.join("sdk/pengvin-mod/include"))
        .include(root.join("sdk/vicehook/inc"))
        .include(root.join("port"))
        .include(root.join("data"))
        .include(root.join("vendor/lua/src"))
        .define("PENGVIN_NATIVE", "1")
        .define("LUA_USE_LINUX", None);
    let pkg_version = env::var("CHAOS_VI_VERSION_OVERRIDE")
        .ok()
        .map(|s| s.trim().to_owned())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| env::var("CARGO_PKG_VERSION").unwrap_or_else(|_| "0.22.0".to_owned()));
    let pkg_name = env::var("CHAOS_VI_NAME_OVERRIDE")
        .ok()
        .map(|s| s.trim().to_owned())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "Chaos VI".to_owned());
    let esc = |s: &str| s.replace('\\', "\\\\").replace('"', "\\\"");
    let ver_define = format!("\"{}\"", esc(&pkg_version));
    let name_define = format!("\"{}\"", esc(&pkg_name));
    b.define("CHAOS_VI_VERSION", ver_define.as_str())
        .define("CHAOS_VI_NAME", name_define.as_str())
        .flag("-g1")
        .flag("-fno-omit-frame-pointer")
        .flag("-fno-gnu-unique")
        .flag("-fvisibility=hidden")
        .flag("-maccumulate-outgoing-args")
        .flag("-Wno-unused-parameter")
        .flag("-Wno-missing-field-initializers")
        .flag("-Wno-class-memaccess")
        .flag("-Wno-deprecated-declarations")
        .flag(format!("-ffile-prefix-map={}=.", root.display()));
    b
}

fn collect_effects(dir: &Path, base: &Path, out: &mut Vec<(String, PathBuf)>) {
    let Ok(entries) = fs::read_dir(dir) else {
        return;
    };
    let mut list: Vec<_> = entries.filter_map(Result::ok).collect();
    list.sort_by_key(|e| e.file_name());
    for entry in list {
        let name = entry.file_name();
        let Some(name_str) = name.to_str() else {
            continue;
        };
        if name_str.starts_with('.') {
            continue;
        }
        let path = entry.path();
        if path.is_dir() {
            collect_effects(&path, base, out);
        } else if path.is_file() {
            let rel = path
                .strip_prefix(base)
                .expect("strip effects base")
                .to_string_lossy()
                .replace('\\', "/");
            out.push((rel, path));
        }
    }
}

fn write_shipped_effects(root: &Path, out: &Path) {
    let effects_dir = root.join("effects");
    let mut files = Vec::new();
    collect_effects(&effects_dir, &effects_dir, &mut files);
    files.sort_by(|a, b| a.0.cmp(&b.0));

    let manifest_path = out.join("shipped_effects.rs");
    let mut f = fs::File::create(&manifest_path).expect("create shipped_effects.rs");
    writeln!(f, "pub const SHIPPED_EFFECTS: &[(&str, &[u8])] = &[").unwrap();
    for (rel, abs) in &files {
        writeln!(
            f,
            "    ({rel:?}, include_bytes!({:?})),",
            abs.to_string_lossy()
        )
        .unwrap();
    }
    writeln!(f, "];").unwrap();
}

fn build_bridge(root: &Path, out: &Path) {
    let bridge_src = root.join("port/chaos_vi_bridge.c");
    let bridge_bin = out.join("chaos-vi-bridge");
    let compiler = cc::Build::new()
        .cpp(false)
        .cargo_metadata(false)
        .get_compiler();
    let status = compiler
        .to_command()
        .arg("-O2")
        .arg("-pthread")
        .arg(&bridge_src)
        .arg("-o")
        .arg(&bridge_bin)
        .status()
        .expect("run C compiler for chaos-vi-bridge");
    assert!(status.success(), "building chaos-vi-bridge failed");
}

fn main() {
    let root = PathBuf::from(env::var_os("CARGO_MANIFEST_DIR").expect("CARGO_MANIFEST_DIR"));
    let out = PathBuf::from(env::var_os("OUT_DIR").expect("OUT_DIR"));

    println!("cargo::rerun-if-changed=port");
    println!("cargo::rerun-if-changed=data");
    println!("cargo::rerun-if-changed=effects");
    println!("cargo::rerun-if-changed=Cargo.toml");
    for var in [
        "CC",
        "CXX",
        "CFLAGS",
        "CXXFLAGS",
        "CHAOS_VI_VERSION_OVERRIDE",
        "CHAOS_VI_NAME_OVERRIDE",
    ] {
        println!("cargo::rerun-if-env-changed={var}");
    }

    // 1. Build standalone host-network bridge executable for embedding / packaging.
    build_bridge(&root, &out);

    // 2. Generate shipped Lua effect manifest for source builds without manual asset copies.
    write_shipped_effects(&root, &out);

    // 3. Compile Lua 5.4.7 as C++ so Lua errors unwind C++ frames cleanly.
    let mut lua_b = cpp_build(&root, "c++17");
    lua_b.warnings(false).flag("-w").flag("-x").flag("c++");
    for src in LUA_SOURCES {
        lua_b.file(root.join(format!("vendor/lua/src/{src}.c")));
    }
    let lua_objs = lua_b.compile_intermediates();

    // 4. Compile miniaudio + stb_vorbis as C.
    let mut audio_b = cc::Build::new();
    audio_b
        .cpp(false)
        .opt_level(2)
        .debug(false)
        .warnings(false)
        .cargo_metadata(false)
        .include(root.join("vendor/audio-lib"))
        .define("NDEBUG", None)
        .flag("-w")
        .flag("-fno-omit-frame-pointer")
        .flag("-fvisibility=hidden")
        .file(root.join("port/audio_impl.c"));
    let audio_objs = audio_b.compile_intermediates();

    // 5. Compile Chaos VI itself.
    let chaos_objs = cpp_build(&root, "c++17")
        .warnings(false)
        .flag("-Wno-write-strings")
        .flag("-Wno-format-truncation")
        .file(root.join("port/chaos_vi.cpp"))
        .compile_intermediates();

    // 6. Compile native PengVIn ABI v1 ViceHook host bridge and bundle everything.
    cpp_build(&root, "c++20")
        .file(root.join("port/vh_host.cpp"))
        .file(root.join("port/bridge_game.cpp"))
        .objects(lua_objs)
        .objects(audio_objs)
        .objects(chaos_objs)
        .compile("chaos_vi_cpp");

    let archive = out.join("libchaos_vi_cpp.a");
    for arg in [
        "-Wl,--whole-archive".to_owned(),
        archive.display().to_string(),
        "-Wl,--no-whole-archive".to_owned(),
        "-lstdc++".to_owned(),
        "-lpthread".to_owned(),
        "-ldl".to_owned(),
        "-lm".to_owned(),
        "-lcurl".to_owned(),
        "-Wl,-z,defs".to_owned(),
    ] {
        println!("cargo::rustc-cdylib-link-arg={arg}");
    }
}
