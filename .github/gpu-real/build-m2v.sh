#!/bin/bash
# SPDX-License-Identifier: MIT
#
# Attempt the official UniXNU metal2vulkan bridge build on the macOS runner:
#   - reuse (or clone) the UniXNU checkout and the drivers/AdrenoMetal submodule
#   - fetch UniXNU/metal2vulkan at the pin in scripts/data/gpu-metal-vulkan-inputs.json
#   - install Rust 1.98.0 + the aarch64-apple-ios target (+ rust-src for the arm64e
#     variant if asked) and llvm-as from Homebrew
#   - run scripts/build-adreno-metal-bridge.py --target ios with the deployment target
#     retargeted from 17.0 to 16.5, producing libadreno_metal_bridge.a
#
# Tolerant: missing rust toolchain / failing cargo writes build/gpu-real/m2v.json with
# status=failed, the exact step/command and the log tail, and exits 0. The archive is
# only reported built when it exists.
set -uo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
OUT="$ROOT/build/gpu-real"
LOGS="$OUT/logs"
WORK="$OUT/work"
UNIXNU="$WORK/unixnu"
M2V="$UNIXNU/.cache/gpu-reference/metal2vulkan"
BUILD_LOG="$LOGS/m2v.log"
TARGET_TRIPLE="aarch64-apple-ios"
RUST_VERSION="${M2V_RUST_VERSION:-1.98.0}"
mkdir -p "$OUT" "$LOGS" "$WORK"
: > "$BUILD_LOG"

export HOMEBREW_NO_AUTO_UPDATE=1 HOMEBREW_NO_INSTALL_CLEANUP=1 HOMEBREW_NO_ENV_HINTS=1
export PATH="$HOME/.cargo/bin:$PATH"

log() { echo "[m2v] $*" | tee -a "$OUT/build.log"; }

write_status() {  # status step detail
    STATUS="$1" STEP_NAME="$2" DETAIL="$3" python3 - "$OUT/m2v.json" <<'PY'
import json, os, sys
data = {
    "status": os.environ["STATUS"],
    "step": os.environ.get("STEP_NAME", ""),
    "detail": os.environ.get("DETAIL", ""),
    "pins": {
        "repository": os.environ.get("M2V_REPO", ""),
        "commit": os.environ.get("M2V_COMMIT", ""),
        "unixnu_commit": os.environ.get("UNIXNU_COMMIT", ""),
        "adreno_metal_commit": os.environ.get("ADRENOMETAL_COMMIT", ""),
    },
    "rust": {
        "version": os.environ.get("RUST_VERSION", ""),
        "cargo": os.environ.get("CARGO_VERSION", ""),
        "target": os.environ.get("TARGET_TRIPLE", ""),
        "toolchain_error": os.environ.get("TOOLCHAIN_ERROR", ""),
    },
    "build_command": os.environ.get("BUILD_COMMAND", ""),
    "iphoneos_deployment_target": os.environ.get("IPHONEOS_DEPLOYMENT_TARGET", ""),
    "llvm_as": os.environ.get("LLVM_AS", ""),
    "archive": os.environ.get("ARCHIVE_PATH", ""),
    "archive_sha256": os.environ.get("ARCHIVE_SHA", ""),
    "archive_bytes": os.environ.get("ARCHIVE_BYTES", ""),
    "log": "logs/m2v.log",
}
json.dump(data, open(sys.argv[1], "w", encoding="utf-8"), indent=2)
open(sys.argv[1], "a").write("\n")
PY
}

export_vars() {
    export M2V_REPO M2V_COMMIT UNIXNU_COMMIT ADRENOMETAL_COMMIT RUST_VERSION CARGO_VERSION
    export TARGET_TRIPLE TOOLCHAIN_ERROR BUILD_COMMAND LLVM_AS IPHONEOS_DEPLOYMENT_TARGET
    export ARCHIVE_PATH ARCHIVE_SHA ARCHIVE_BYTES
}

fail_step() {  # step detail
    export_vars
    log "FAILED at $1: $2"
    tail -n 120 "$BUILD_LOG" >> "$OUT/build.log"
    write_status failed "$1" "$2"
    exit 0
}

# 1. UniXNU checkout and the AdrenoMetal submodule (bridge sources, patches, headers).
if [ ! -d "$UNIXNU/.git" ]; then
    log "cloning UniXNU"
    for attempt in 1 2 3; do
        rm -rf "$UNIXNU"
        if git clone --depth 1 https://github.com/UniXNU/UniXNU.git "$UNIXNU" >> "$BUILD_LOG" 2>&1; then break; fi
        sleep 10
    done
    [ -d "$UNIXNU/.git" ] || fail_step clone-unixnu "git clone failed"
fi
UNIXNU_COMMIT=$(git -C "$UNIXNU" rev-parse HEAD)
log "initialising drivers/AdrenoMetal (bridge sources and patches)"
git -C "$UNIXNU" submodule update --init --depth 1 drivers/AdrenoMetal >> "$BUILD_LOG" 2>&1 ||
    fail_step submodule-adrenometal "drivers/AdrenoMetal submodule failed"
[ -f "$UNIXNU/drivers/AdrenoMetal/bridge/NativeMetalBridge.rs" ] ||
    fail_step submodule-adrenometal "bridge sources missing"
ADRENOMETAL_COMMIT=$(git -C "$UNIXNU/drivers/AdrenoMetal" rev-parse HEAD)

# 2. The pinned metal2vulkan translator.
PINS_FILE="$UNIXNU/scripts/data/gpu-metal-vulkan-inputs.json"
[ -f "$PINS_FILE" ] || fail_step pins "missing $PINS_FILE"
M2V_REPO=$(python3 -c "import json;print(json.load(open('$PINS_FILE'))['translator']['repository'])")
M2V_COMMIT=$(python3 -c "import json;print(json.load(open('$PINS_FILE'))['translator']['commit'])")
log "metal2vulkan pin $M2V_REPO @ $M2V_COMMIT"
rm -rf "$M2V"
mkdir -p "$M2V"
git -C "$M2V" init -q || fail_step fetch-m2v "git init failed"
git -C "$M2V" remote add origin "$M2V_REPO"
if ! git -C "$M2V" fetch --depth 1 --filter=blob:none origin "$M2V_COMMIT" >> "$BUILD_LOG" 2>&1; then
    fail_step fetch-m2v "could not fetch $M2V_COMMIT from $M2V_REPO"
fi
git -C "$M2V" config core.autocrlf false
git -C "$M2V" checkout FETCH_HEAD >> "$BUILD_LOG" 2>&1 || fail_step fetch-m2v "checkout failed"
[ "$(git -C "$M2V" rev-parse HEAD)" = "$M2V_COMMIT" ] || fail_step fetch-m2v "HEAD does not match the pin"

# 3. Rust toolchain: the bridge pins Rust 1.98.0 and the aarch64-apple-ios std.
log "installing Rust $RUST_VERSION for $TARGET_TRIPLE"
if ! command -v rustup > /dev/null 2>&1; then
    TOOLCHAIN_ERROR="rustup missing"
    if ! curl --proto '=https' --tlsv1.2 -sSf https://sh.rustup.rs | sh -s -- -y --default-toolchain "$RUST_VERSION" >> "$BUILD_LOG" 2>&1; then
        TOOLCHAIN_ERROR="rustup install failed; install Rust $RUST_VERSION with rustup"
    fi
    export PATH="$HOME/.cargo/bin:$PATH"
fi
if ! command -v rustup > /dev/null 2>&1; then
    fail_step rustup "${TOOLCHAIN_ERROR:-rustup is not available}"
fi
if ! rustup toolchain install "$RUST_VERSION" --profile minimal >> "$BUILD_LOG" 2>&1; then
    TOOLCHAIN_ERROR="rustup toolchain install $RUST_VERSION failed (the bridge pins that exact release)"
    fail_step rustup "$TOOLCHAIN_ERROR"
fi
if ! rustup target add "$TARGET_TRIPLE" --toolchain "$RUST_VERSION" >> "$BUILD_LOG" 2>&1; then
    TOOLCHAIN_ERROR="rustup target add $TARGET_TRIPLE failed"
    fail_step rustup-target "$TOOLCHAIN_ERROR"
fi
CARGO_VERSION=$(cargo "+$RUST_VERSION" --version 2> /dev/null || echo unknown)
log "cargo $CARGO_VERSION"

# 4. llvm-as for the AIR fixtures the selftest embeds.
log "installing Homebrew LLVM for llvm-as"
if ! brew install llvm >> "$BUILD_LOG" 2>&1; then
    fail_step llvm "brew install llvm failed"
fi
LLVM_AS="/opt/homebrew/opt/llvm/bin/llvm-as"
[ -x "$LLVM_AS" ] || fail_step llvm "llvm-as missing at $LLVM_AS"
"$LLVM_AS" --version | head -1 >> "$BUILD_LOG" 2>&1

# 5. Retarget the deployment target (17.0 -> 16.5) and build the bridge archive.
BUILD_COMMAND="python3 unixnu/scripts/build-adreno-metal-bridge-ios16.py --target ios"
log "building: $BUILD_COMMAND"
RETARGETED="$UNIXNU/scripts/build-adreno-metal-bridge-ios16.py"
cp "$UNIXNU/scripts/build-adreno-metal-bridge.py" "$RETARGETED" || fail_step retarget "copy failed"
if ! python3 - "$RETARGETED" <<'PY'
import sys
path = sys.argv[1]
source = open(path).read()
patched = source.replace("IPHONEOS_DEPLOYMENT_TARGET='27.0' if args.target == 'ios27' else '17.0'",
                         "IPHONEOS_DEPLOYMENT_TARGET='27.0' if args.target == 'ios27' else '16.5'")
if patched == source:
    sys.exit("the official IPHONEOS_DEPLOYMENT_TARGET expression was not found")
open(path, "w").write(patched)
PY
then
    fail_step retarget "could not rewrite the iOS deployment target"
fi
IPHONEOS_DEPLOYMENT_TARGET=16.5
export IPHONEOS_DEPLOYMENT_TARGET
if ! (cd "$UNIXNU" && python3 scripts/build-adreno-metal-bridge-ios16.py --target ios) >> "$BUILD_LOG" 2>&1; then
    fail_step m2v-build "build-adreno-metal-bridge-ios16.py --target ios failed"
fi
ARCHIVE="$UNIXNU/build/adreno-metal-bridge/ios/libadreno_metal_bridge.a"
[ -f "$ARCHIVE" ] || fail_step m2v-build "archive missing at $ARCHIVE"
cp "$ARCHIVE" "$OUT/libadreno_metal_bridge.a" || fail_step m2v-build "copy failed"
ARCHIVE_PATH="$OUT/libadreno_metal_bridge.a"
ARCHIVE_SHA=$(shasum -a 256 "$ARCHIVE_PATH" | awk '{print $1}')
ARCHIVE_BYTES=$(stat -f %z "$ARCHIVE_PATH")
file "$ARCHIVE_PATH" | tee -a "$OUT/build.log"
log "metal2vulkan bridge built: $ARCHIVE_PATH ($ARCHIVE_BYTES B, sha256 $ARCHIVE_SHA)"
export_vars
write_status built "" "metal2vulkan bridge archive built"
log "done"
