#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
CUSTOM_MOD_DIR="${PENGVIN_MOD_DIR:-}"

PROFILE=""
DEV_MODE=0
LUA_ONLY=0
FORCE_BRIDGE=0

for arg in "$@"; do
    case "$arg" in
        --dev|-d)
            DEV_MODE=1
            ;;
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
  --dev,     -d   Install isolated dev build to ~/.local/share/PengVIn/mods/chaos-vi-dev
                  with name "Chaos VI (Dev)" and "<version>-dev.<sha>[+dirty]" (defaults to --quick)
  --release, -r   Build libchaos_vi.so with --release (default without --dev)
  --quick,   -q   Build libchaos_vi.so with --profile quick (faster dev rebuilds)
  --lua-only,-l   Only sync effects/, mod.toml, and icon.png (skip C++/Rust compilation)
  --bridge,  -b   Force rebuild of chaos-vi-bridge
  --help,    -h   Show this help

Environment:
  PENGVIN_MOD_DIR Override install path (default: ~/.local/share/PengVIn/mods/chaos-vi,
                  or ~/.local/share/PengVIn/mods/chaos-vi-dev with --dev)
EOF
            exit 0
            ;;
        *)
            echo "Unknown option: $arg (use --help)" >&2
            exit 1
            ;;
    esac
done

if [[ -z "$PROFILE" ]]; then
    if [[ "$DEV_MODE" -eq 1 ]]; then
        PROFILE="quick"
    else
        PROFILE="release"
    fi
fi

if [[ -n "$CUSTOM_MOD_DIR" ]]; then
    MOD_DIR="$CUSTOM_MOD_DIR"
elif [[ "$DEV_MODE" -eq 1 ]]; then
    MOD_DIR="$HOME/.local/share/PengVIn/mods/chaos-vi-dev"
else
    MOD_DIR="$HOME/.local/share/PengVIn/mods/chaos-vi"
fi

INSTALL_NAME="Chaos VI"
BASE_VERSION="$(sed -n 's/^version = "\(.*\)"$/\1/p' "$ROOT/mod.toml" | head -n 1)"
INSTALL_VERSION="${BASE_VERSION:-0.0.0}"
if [[ "$DEV_MODE" -eq 1 ]]; then
    GIT_SHA="$(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null || echo "local")"
    DIRTY_SUFFIX=""
    if [[ -n "$(git -C "$ROOT" status --porcelain 2>/dev/null)" ]]; then
        DIRTY_SUFFIX="+dirty"
    fi
    INSTALL_NAME="Chaos VI (Dev)"
    INSTALL_VERSION="${INSTALL_VERSION}-dev.${GIT_SHA}${DIRTY_SUFFIX}"
fi

mkdir -p "$MOD_DIR/ChaosVI/effects"

if [[ "$LUA_ONLY" -eq 0 ]]; then
    echo "==> Building libchaos_vi.so (profile: $PROFILE, name: $INSTALL_NAME, version: $INSTALL_VERSION)..."
    BUILD_ENV=()
    if [[ "$DEV_MODE" -eq 1 ]]; then
        BUILD_ENV=(
            "CHAOS_VI_NAME_OVERRIDE=$INSTALL_NAME"
            "CHAOS_VI_VERSION_OVERRIDE=$INSTALL_VERSION"
        )
    else
        BUILD_ENV=(
            "-u" "CHAOS_VI_NAME_OVERRIDE"
            "-u" "CHAOS_VI_VERSION_OVERRIDE"
        )
    fi
    if [[ "$PROFILE" == "release" ]]; then
        (cd "$ROOT" && env "${BUILD_ENV[@]}" cargo build --release)
        SO_PATH="$ROOT/target/release/libchaos_vi.so"
    else
        (cd "$ROOT" && env "${BUILD_ENV[@]}" cargo build --profile "$PROFILE")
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
if [[ "$DEV_MODE" -eq 1 ]]; then
    sed -i -e "s|^name = .*|name = \"$INSTALL_NAME\"|" -e "s|^version = .*|version = \"$INSTALL_VERSION\"|" "$MOD_DIR/mod.toml"
fi
if [[ -f "$ROOT/icon.png" ]]; then
    install -m 644 "$ROOT/icon.png" "$MOD_DIR/icon.png"
fi
rm -rf "$MOD_DIR/ChaosVI/effects/Chaos VI" "$MOD_DIR/ChaosVI/effects/ChaosModV Classics"
for pack_dir in "$ROOT/effects"/*/; do
    [[ -d "$pack_dir" ]] || continue
    pack_name="$(basename "$pack_dir")"
    rm -rf "$MOD_DIR/ChaosVI/effects/$pack_name"
    mkdir -p "$MOD_DIR/ChaosVI/effects/$pack_name"
    cp -a "$pack_dir/." "$MOD_DIR/ChaosVI/effects/$pack_name/"
done

MODS_ROOT="$(dirname "$MOD_DIR")"
SELF_ID="$(basename "$MOD_DIR")"
STATE_FILE="$MODS_ROOT/.pengvin/state.toml"
if [[ "$DEV_MODE" -eq 1 && -f "$STATE_FILE" ]]; then
    OTHER_ENABLED=()
    SELF_ENABLED=0
    IN_ENABLED=0
    while IFS= read -r line; do
        line="${line%%#*}"
        line="$(echo "$line" | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//')"
        [[ -z "$line" ]] && continue
        if [[ "$line" == \[*\] ]]; then
            [[ "$line" == "[enabled]" ]] && IN_ENABLED=1 || IN_ENABLED=0
            continue
        fi
        [[ "$IN_ENABLED" -eq 1 ]] || continue
        if [[ "$line" =~ ^([A-Za-z0-9._-]+)[[:space:]]*=[[:space:]]*true$ ]]; then
            id="${BASH_REMATCH[1]}"
            if [[ "$id" == "$SELF_ID" ]]; then
                SELF_ENABLED=1
            elif [[ -f "$MODS_ROOT/$id/mod.toml" ]] && grep -q '^library = "libchaos_vi\.so"$' "$MODS_ROOT/$id/mod.toml"; then
                OTHER_ENABLED+=("$id")
            fi
        fi
    done < "$STATE_FILE"
    if [[ "${#OTHER_ENABLED[@]}" -gt 0 ]]; then
        if [[ "$SELF_ENABLED" -eq 1 ]]; then
            echo "WARNING: Both '$SELF_ID' and (${OTHER_ENABLED[*]}) are enabled in $STATE_FILE." >&2
            echo "         Disable the non-dev copy in PengVIn -> Mods to avoid hotkey, vkcapture, and port 9091 conflicts." >&2
        else
            echo "NOTE: Another Chaos VI install (${OTHER_ENABLED[*]}) is currently enabled in $STATE_FILE." >&2
            echo "      Remember to disable it in PengVIn -> Mods before enabling '$SELF_ID'." >&2
        fi
    fi
fi

echo "==> Done! Installed $INSTALL_NAME ($INSTALL_VERSION) to $MOD_DIR"
