#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MOD_DIR="${PENGVIN_MOD_DIR:-$HOME/.local/share/PengVIn/mods/chaos-vi}"

PROFILE="release"
LUA_ONLY=0
FORCE_BRIDGE=0

for arg in "$@"; do
    case "$arg" in
        --quick|-q)
            PROFILE="quick"
            ;;
        --release|-r)
            PROFILE="release"
            ;;
        --lua-only|-l)
            LUA_ONLY=1
            ;;
        --bridge|-b)
            FORCE_BRIDGE=1
            ;;
        --help|-h)
            cat <<'EOF'
Usage: ./install.sh [options]

Build Chaos VI and install it directly into PengVIn's mod directory.

Options:
  --release, -r   Build libchaos_vi.so with --release (default)
  --quick,   -q   Build libchaos_vi.so with --profile quick (faster dev rebuilds)
  --lua-only,-l   Only sync effects/, mod.toml, icons, and README (skip C++/Rust compilation)
  --bridge,  -b   Force rebuild of chaos-vi-bridge
  --help,    -h   Show this help

Environment:
  PENGVIN_MOD_DIR Override install path (default: ~/.local/share/PengVIn/mods/chaos-vi)
EOF
            exit 0
            ;;
        *)
            echo "Unknown option: $arg (use --help)" >&2
            exit 1
            ;;
    esac
done

mkdir -p "$MOD_DIR/ChaosVI/effects"

if [[ "$LUA_ONLY" -eq 0 ]]; then
    echo "==> Building libchaos_vi.so (profile: $PROFILE)..."
    if [[ "$PROFILE" == "release" ]]; then
        (cd "$ROOT" && cargo build --release)
        SO_PATH="$ROOT/target/release/libchaos_vi.so"
    else
        (cd "$ROOT" && cargo build --profile "$PROFILE")
        SO_PATH="$ROOT/target/$PROFILE/libchaos_vi.so"
    fi
    install -m 755 "$SO_PATH" "$MOD_DIR/libchaos_vi.so"

    BRIDGE_SRC="$ROOT/port/chaos_vi_bridge.c"
    BRIDGE_DST="$MOD_DIR/chaos-vi-bridge"
    if [[ "$FORCE_BRIDGE" -eq 1 || ! -x "$BRIDGE_DST" || "$BRIDGE_SRC" -nt "$BRIDGE_DST" ]]; then
        echo "==> Building chaos-vi-bridge..."
        gcc -O2 -pthread "$BRIDGE_SRC" -o "$ROOT/chaos-vi-bridge"
        install -m 755 "$ROOT/chaos-vi-bridge" "$BRIDGE_DST"
    fi
fi

echo "==> Syncing mod.toml and Lua effects to $MOD_DIR..."
WAS_ENABLED=0
if [[ -f "$MOD_DIR/mod.toml" ]] && grep -q '^enabled = true' "$MOD_DIR/mod.toml"; then
    WAS_ENABLED=1
fi
install -m 644 "$ROOT/mod.toml" "$MOD_DIR/mod.toml"
if [[ "$WAS_ENABLED" -eq 1 ]]; then
    sed -i 's/^enabled = false$/enabled = true/' "$MOD_DIR/mod.toml"
fi
if [[ -f "$ROOT/icon.png" ]]; then
    install -m 644 "$ROOT/icon.png" "$MOD_DIR/icon.png"
fi
if [[ -f "$ROOT/icon-lg.png" ]]; then
    install -m 644 "$ROOT/icon-lg.png" "$MOD_DIR/icon-lg.png"
fi
if [[ -f "$ROOT/README.md" ]]; then
    install -m 644 "$ROOT/README.md" "$MOD_DIR/README.md"
fi
rm -rf "$MOD_DIR/ChaosVI/effects/Chaos VI" "$MOD_DIR/ChaosVI/effects/ChaosModV Classics"
for pack_dir in "$ROOT/effects"/*/; do
    [[ -d "$pack_dir" ]] || continue
    pack_name="$(basename "$pack_dir")"
    rm -rf "$MOD_DIR/ChaosVI/effects/$pack_name"
    mkdir -p "$MOD_DIR/ChaosVI/effects/$pack_name"
    cp -a "$pack_dir/." "$MOD_DIR/ChaosVI/effects/$pack_name/"
done

echo "==> Done! Installed to $MOD_DIR"
