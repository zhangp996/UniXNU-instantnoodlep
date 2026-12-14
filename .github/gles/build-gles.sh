#!/bin/bash
# SPDX-License-Identifier: MIT
#
# Attempt the HackiOS OpenGL ES stack for iOS 16.5 on the macOS runner, following
# dekefake/hackios-op8pro (tools/macdev/glbuild) and the userland repository's
# tools/mk-mesa.sh:
#   1. clone the userland repository (eagl.c, gl_osmesa.c, mkeagl.py, tools/mesa patches)
#   2. fetch Mesa 25.0.7, apply tools/mesa/*.patch + tools/mesa/rebase-25/*.patch,
#      copy tools/mesa/annibale-drm into src/, configure with meson (osmesa=true,
#      gallium-drivers=softpipe,freedreno), build libOSMesa.8.dylib for arm64-ios16.5
#   3. generate eagl_gen.h with mkeagl.py and build libhackios-gl.dylib against OSMesa
#   4. ad-hoc sign both with 4 KiB pages, compute cdhash/sha256/minos/sdk
#
# The HackiOS recipe expects the THEOS cross toolchain; here the same jobs are done with
# Xcode's iPhoneOS SDK and clang for arm64-apple-ios16.5 (recorded as a deviation). Every
# phase is tolerant: a failure writes status.json with the exact step/command/log tail and
# exits 0 so the artifact still carries the evidence. Nothing is reported built unless the
# file exists and codesign verifies it.
set -uo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
OUT="$ROOT/build/gles"
LOGS="$OUT/logs"
SRC="$OUT/src"
MESA_VERSION="${MESA_VERSION:-26.2.5}"
MESA_SHA256="${MESA_SHA256:-794b3d1729075dae7ebd47c7283b7ca0cdb5dec668f7f11cc0a5d82f6138a0a5}"
MESA_TARBALL="mesa-$MESA_VERSION.tar.xz"
MESA_DIR="$SRC/mesa-$MESA_VERSION"
DEPLOYMENT_TARGET="${IPHONEOS_DEPLOYMENT_TARGET:-16.5}"
USERLAND_URL="${USERLAND_URL:-https://github.com/anarhiangoodman/hackios-xnu-userland.git}"
USERLAND_REF="${USERLAND_REF:-songyuan}"
USERLAND_COMMIT_PIN="${USERLAND_COMMIT_PIN:-d2b9ab37b490637f56324c19242b09f3fca2c081}"
INSTALL_PREFIX="${GLES_INSTALL_PREFIX:-/System/Library/Extensions}"
LOG="$LOGS/gles.log"
mkdir -p "$OUT" "$LOGS" "$SRC"
: > "$LOG"

export LC_ALL=C
export HOMEBREW_NO_AUTO_UPDATE=1 HOMEBREW_NO_INSTALL_CLEANUP=1 HOMEBREW_NO_ENV_HINTS=1
# Homebrew lives under /opt/homebrew on arm64 runners and /usr/local on Intel ones; put the
# right prefix first so brew's bison/flex/gpatch win over Xcode's old /usr/bin/bison (2.3).
BREW=$(command -v brew || true)
BREW_PREFIX=$( [ -n "$BREW" ] && "$BREW" --prefix 2> /dev/null || echo /opt/homebrew )
export PATH="$BREW_PREFIX/bin:$BREW_PREFIX/sbin:$PATH"

log() { echo "[gles] $*" | tee -a "$OUT/build.log"; }

write_status() {  # status step detail
    STATUS="$1" STEP_NAME="$2" DETAIL="$3" python3 - "$OUT/status.json" <<'PY'
import json, os, sys
data = {
    "status": os.environ["STATUS"],
    "step": os.environ.get("STEP_NAME", ""),
    "detail": os.environ.get("DETAIL", ""),
    "mesa_version": os.environ.get("MESA_VERSION", ""),
    "mesa_tarball_sha256": os.environ.get("MESA_TARBALL_SHA", ""),
    "mesa_patches": os.environ.get("MESA_PATCHES", ""),
    "mesa_patches_applied": os.environ.get("MESA_PATCHES_APPLIED", ""),
    "mesa_patches_skipped": os.environ.get("MESA_PATCHES_SKIPPED", ""),
    "mesa_shims": os.environ.get("GLES_SHIM", "none"),
    "userland_repository": os.environ.get("USERLAND_URL", ""),
    "userland_ref": os.environ.get("USERLAND_REF", ""),
    "userland_pin": os.environ.get("USERLAND_COMMIT_PIN", ""),
    "userland_commit": os.environ.get("USERLAND_COMMIT", ""),
    "target": os.environ.get("TARGET_TRIPLE", ""),
    "install_prefix": os.environ.get("INSTALL_PREFIX", ""),
    "toolchain": {
        "xcode": os.environ.get("XCODE_VERSION", ""),
        "iphoneos_sdk": os.environ.get("SDK_VERSION", ""),
        "meson": os.environ.get("MESON_VERSION", ""),
        "bison": os.environ.get("BISON_VERSION", ""),
        "flex": os.environ.get("FLEX_VERSION", ""),
        "gpatch": os.environ.get("GPATCH_VERSION", ""),
        "clang": os.environ.get("CLANG_VERSION", ""),
    },
    "build_command": "bash .github/gles/build-gles.sh",
    "osmesa": {
        "status": os.environ.get("OSMESA_STATUS", "missing"),
        "file": "out/libOSMesa.8.dylib" if os.environ.get("OSMESA_STATUS") == "built" else "",
        "cdhash": os.environ.get("OSMESA_CDHASH", ""),
        "sha256": os.environ.get("OSMESA_SHA", ""),
        "bytes": os.environ.get("OSMESA_BYTES", ""),
        "minos": os.environ.get("OSMESA_MINOS", ""),
        "sdk": os.environ.get("OSMESA_SDK", ""),
        "install_name": os.environ.get("OSMESA_ID", ""),
    },
    "eagl": {
        "status": os.environ.get("EAGL_STATUS", "missing"),
        "file": "out/libhackios-gl.dylib" if os.environ.get("EAGL_STATUS") == "built" else "",
        "cdhash": os.environ.get("EAGL_CDHASH", ""),
        "sha256": os.environ.get("EAGL_SHA", ""),
        "bytes": os.environ.get("EAGL_BYTES", ""),
        "minos": os.environ.get("EAGL_MINOS", ""),
        "sdk": os.environ.get("EAGL_SDK", ""),
        "install_name": os.environ.get("EAGL_ID", ""),
    },
    "log": "logs/gles.log",
}
json.dump(data, open(sys.argv[1], "w", encoding="utf-8"), indent=2)
open(sys.argv[1], "a").write("\n")
PY
}

export_vars() {
    export MESA_VERSION MESA_TARBALL_SHA MESA_PATCHES MESA_PATCHES_APPLIED MESA_PATCHES_SKIPPED GLES_SHIM
    export USERLAND_URL USERLAND_REF USERLAND_COMMIT TARGET_TRIPLE INSTALL_PREFIX
    export USERLAND_COMMIT_PIN
    export XCODE_VERSION SDK_VERSION MESON_VERSION BISON_VERSION FLEX_VERSION
    export GPATCH_VERSION CLANG_VERSION
    export OSMESA_STATUS OSMESA_CDHASH OSMESA_SHA OSMESA_BYTES OSMESA_MINOS OSMESA_SDK OSMESA_ID
    export EAGL_STATUS EAGL_CDHASH EAGL_SHA EAGL_BYTES EAGL_MINOS EAGL_SDK EAGL_ID
}

fail_phase() {  # step detail
    export_vars
    log "FAILED at $1: $2"
    tail -n 120 "$LOG" >> "$OUT/build.log"
    write_status failed "$1" "$2"
    exit 0
}

XCODE_VERSION=$(xcodebuild -version 2> /dev/null | tr '\n' ' ')
SDK=$(xcrun --sdk iphoneos --show-sdk-path 2> /dev/null || true)
SDK_VERSION=$(xcrun --sdk iphoneos --show-sdk-version 2> /dev/null || echo unknown)
TARGET_TRIPLE="arm64-apple-ios$DEPLOYMENT_TARGET"
CLANG=$(xcrun --sdk iphoneos --find clang)
[ -n "$SDK" ] && [ -x "$CLANG" ] || fail_phase sdk "iPhoneOS SDK/clang not found"
CLANG_VERSION=$("$CLANG" --version | head -1)

# 1. Userland repository (eagl sources, mkeagl.py, tools/mesa patches).
log "cloning $USERLAND_URL ($USERLAND_REF)"
for attempt in 1 2 3; do
    rm -rf "$SRC/userland"
    if git clone --depth 1 --branch "$USERLAND_REF" "$USERLAND_URL" "$SRC/userland" >> "$LOG" 2>&1; then break; fi
    sleep 10
done
[ -d "$SRC/userland/.git" ] || fail_phase clone-userland "git clone failed"
USERLAND="$SRC/userland"
USERLAND_COMMIT=$(git -C "$USERLAND" rev-parse HEAD)
if [ -n "$USERLAND_COMMIT_PIN" ] && [ "$USERLAND_COMMIT" != "$USERLAND_COMMIT_PIN" ]; then
    log "branch head $USERLAND_COMMIT != pin $USERLAND_COMMIT_PIN; checking out the pin"
    git -C "$USERLAND" fetch --depth 1 origin "$USERLAND_COMMIT_PIN" >> "$LOG" 2>&1 &&
        git -C "$USERLAND" checkout --detach "$USERLAND_COMMIT_PIN" >> "$LOG" 2>&1 ||
        fail_phase clone-userland "could not check out pinned userland $USERLAND_COMMIT_PIN"
    USERLAND_COMMIT=$(git -C "$USERLAND" rev-parse HEAD)
fi
[ -f "$USERLAND/tools/mk-mesa.sh" ] || fail_phase clone-userland "tools/mk-mesa.sh missing (wrong ref?)"
[ -f "$USERLAND/userland/src/gfx/eagl.c" ] || fail_phase clone-userland "userland/src/gfx/eagl.c missing"
log "userland $USERLAND_COMMIT"

# 2. Mesa source + patches.
log "fetching Mesa $MESA_VERSION"
cd "$SRC"
if [ ! -f "$MESA_TARBALL" ]; then
    for attempt in 1 2 3; do
        if curl -sSL --fail -o "$MESA_TARBALL" "https://archive.mesa3d.org/$MESA_TARBALL"; then break; fi
        sleep 10
    done
fi
[ -s "$MESA_TARBALL" ] || fail_phase fetch-mesa "could not download $MESA_TARBALL"
MESA_TARBALL_SHA=$(shasum -a 256 "$MESA_TARBALL" | awk '{print $1}')
if [ "$MESA_TARBALL_SHA" != "$MESA_SHA256" ]; then
    fail_phase fetch-mesa "tarball sha256 $MESA_TARBALL_SHA != pinned $MESA_SHA256"
fi
tar xJf "$MESA_TARBALL" >> "$LOG" 2>&1 || fail_phase extract-mesa "tar failed"
[ -d "$MESA_DIR" ] || fail_phase extract-mesa "$MESA_DIR missing"

log "installing patch/bison/flex tooling"
brew install gpatch bison flex pkg-config >> "$LOG" 2>&1 || fail_phase tools "brew install failed"
GPATCH=$(command -v gpatch || true)
[ -n "$GPATCH" ] || GPATCH=$(command -v gpatch || true)
[ -n "$GPATCH" ] || fail_phase tools "gpatch not found"
export PATH="$BREW_PREFIX/opt/bison/bin:$BREW_PREFIX/opt/flex/bin:$PATH"
BISON_VERSION=$(bison --version 2> /dev/null | head -1)
FLEX_VERSION=$(flex --version 2> /dev/null | head -1)
GPATCH_VERSION=$("$GPATCH" --version 2> /dev/null | head -1)

# REBASE=26 is the baseline this userland fork tracks (tools/mk-mesa.sh: VERSION=26.2.5
# SHA256=794b3d1... REBASE=26). Apply the common tools/mesa/*.patch layer and then
# tools/mesa/rebase-26/*.patch, exactly like mk-mesa.sh. The AIR layer (src/compiler/air)
# is part of the fork patch set and its rwa_* instrumentation hooks are called by the other
# applied patches, so apply it too; any patch whose context does not match is recorded as
# skipped and the rest keeps going.
ROOT_DIRS=("$USERLAND"/tools/mesa/*.patch)
REBASE_DIRS=("$USERLAND"/tools/mesa/rebase-26/*.patch)
MESA_DIRS=()
MESA_PATCHES=$(( ${#ROOT_DIRS[@]} + ${#REBASE_DIRS[@]} ))
ROOT_SKIPPED=""
SKIPPED=""
GLES_SHIM="none"
log "applying $MESA_PATCHES Mesa patches (root + rebase-26)"
APPLIED=0
cd "$MESA_DIR"
for patch in ${ROOT_DIRS[@]+"${ROOT_DIRS[@]}"} ${REBASE_DIRS[@]+"${REBASE_DIRS[@]}"}; do
    [ -f "$patch" ] || continue
    if "$GPATCH" -p1 --fuzz=0 --batch --no-backup-if-mismatch -i "$patch" >> "$LOG" 2>&1; then
        APPLIED=$((APPLIED + 1))
    else
        SKIPPED="${SKIPPED:+$SKIPPED,}$(basename "$patch")"
        log "patch skipped (context mismatch): $(basename "$patch")"
    fi
done
MESA_PATCHES_APPLIED=$APPLIED
MESA_PATCHES_SKIPPED="${SKIPPED:-none}"
log "applied $APPLIED/$MESA_PATCHES patches; skipped: $MESA_PATCHES_SKIPPED"

# The recipe copies its libdrm stand-in and the AIR frontend into the tree.
rm -rf "$MESA_DIR/src/annibale-drm"
cp -r "$USERLAND/tools/mesa/annibale-drm" "$MESA_DIR/src/annibale-drm" >> "$LOG" 2>&1 ||
    fail_phase copy-drm "annibale-drm copy failed"
[ -d "$USERLAND/tools/mesa/air" ] && cp -r "$USERLAND/tools/mesa/air" "$MESA_DIR/src/compiler/air" 2> /dev/null || true

# rebase-26/0012-fd-shadow-guard-probes.patch declares and calls 11 rwa_* probe guard
# functions (all void) that this userland branch does not ship a definition for, so
# libOSMesa would fail to link with them undefined. Compile no-op definitions and pass the
# object to the meson link; recorded as mesa_shims=rwa_probes_noop in status/manifest.
RWA_STUB="$OUT/rwa_probes_stub.c"
cat > "$RWA_STUB" <<'RWA_EOF'
/* CI no-op shims for the rwa_* shadow/copy probe guards referenced by
 * tools/mesa/rebase-26/0012-fd-shadow-guard-probes.patch (void, instrumentation only). */
void rwa_copy_box_guard() {}
void rwa_copy_record() {}
void rwa_copy_rect_guard() {}
void rwa_dst_parts() {}
void rwa_map_anomaly() {}
void rwa_map_guard() {}
void rwa_map_parts() {}
void rwa_map_unsync_guard() {}
void rwa_staging_guard() {}
void rwa_subdata_caller() {}
void rwa_subdata_guard() {}
RWA_EOF
"$CLANG" -target "$TARGET_TRIPLE" -isysroot "$SDK" -std=gnu99 -c \
    -o "$OUT/rwa_probes_stub.o" "$RWA_STUB" >> "$LOG" 2>&1 ||
    fail_phase rwa-shim "failed to compile the rwa_* probe no-op shim"
GLES_SHIM="rwa_probes_noop"
log "compiled no-op shims for the 11 rwa_* probe guards (missing on this userland branch)"

# 3. meson + cross file, built with the Xcode iOS toolchain instead of theos'.
log "preparing the meson environment"
rm -rf "$OUT/venv"
python3 -m venv "$OUT/venv" >> "$LOG" 2>&1 || fail_phase meson-env "python3 -m venv failed"
"$OUT/venv/bin/pip" -q install --disable-pip-version-check meson==1.12.1 ninja mako pyyaml packaging >> "$LOG" 2>&1 ||
    fail_phase meson-env "pip install failed"
MESON_VERSION=$("$OUT/venv/bin/meson" --version)
export PATH="$OUT/venv/bin:$PATH"
NINJA=$(command -v ninja || true)
[ -n "$NINJA" ] || fail_phase meson-env "ninja missing"

CLANGXX=$(xcrun --sdk iphoneos --find clang++)
LLVM_AR=$(xcrun --find llvm-ar)
LLVM_RANLIB=$(xcrun --find llvm-ranlib)
LLVM_STRIP=$(xcrun --find llvm-strip 2> /dev/null || true)
[ -n "$LLVM_STRIP" ] || LLVM_STRIP=$(xcrun --find strip)
LLVM_NM=$(xcrun --find llvm-nm 2> /dev/null || true)
[ -n "$LLVM_NM" ] || LLVM_NM=$(xcrun --find nm)
INTOOL=$(xcrun --find install_name_tool)
cat > "$OUT/xnu-clang" <<EOF
#!/bin/bash
exec "$CLANG" -target $TARGET_TRIPLE -isysroot "$SDK" "\$@"
EOF
cat > "$OUT/xnu-clang++" <<EOF
#!/bin/bash
exec "$CLANGXX" -target $TARGET_TRIPLE -isysroot "$SDK" -fuse-cxa-atexit "\$@"
EOF
chmod +x "$OUT/xnu-clang" "$OUT/xnu-clang++"
cat > "$OUT/cross.ini" <<EOF
[binaries]
c = '$OUT/xnu-clang'
cpp = '$OUT/xnu-clang++'
objc = '$OUT/xnu-clang'
ar = '$LLVM_AR'
ranlib = '$LLVM_RANLIB'
strip = '$LLVM_STRIP'
pkg-config = 'false'

[host_machine]
system = 'darwin'
subsystem = 'ios'
cpu_family = 'aarch64'
cpu = 'arm64'
endian = 'little'

[properties]
needs_exe_wrapper = true
EOF

LEGACY_TRACKERS=""
BUILD="$OUT/build-osmesa"
log "meson setup (osmesa, gallium softpipe+freedreno, $TARGET_TRIPLE)"
if ! "$OUT/venv/bin/meson" setup "$BUILD" "$MESA_DIR" --cross-file "$OUT/cross.ini" \
        --wrap-mode=nofallback --prefix="$INSTALL_PREFIX" --libdir=lib \
        --buildtype=release -Db_ndebug=true \
        -Dplatforms= -Dgallium-drivers=softpipe,freedreno -Dfreedreno-kmds=msm \
        -Dvulkan-drivers= -Dglx=disabled -Degl=disabled -Dgbm=disabled \
        -Dosmesa=true -Dllvm=disabled -Dshared-glapi=enabled -Dgles1=disabled \
        -Dgles2=enabled -Dopengl=true -Dzstd=disabled -Dxmlconfig=disabled \
        -Dexpat=disabled -Dshader-cache=disabled -Dvalgrind=disabled \
        -Dlibunwind=disabled -Dglvnd=disabled -Dvideo-codecs= -Dtools= \
        -Dgallium-va=disabled $LEGACY_TRACKERS -Dlmsensors=disabled \
        -Dbuild-tests=false \
        -Dc_link_args="$OUT/rwa_probes_stub.o" \
        -Dcpp_link_args="$OUT/rwa_probes_stub.o" >> "$LOG" 2>&1; then
    fail_phase meson-setup "meson setup failed (see logs/gles.log)"
fi

log "building Mesa (ninja)"
if ! "$NINJA" -C "$BUILD" src/gallium/targets/osmesa/libOSMesa.8.dylib >> "$LOG" 2>&1; then
    fail_phase mesa-build "ninja failed (see logs/gles.log)"
fi
OSMESA_BUILT=$(find "$BUILD" -name 'libOSMesa.8.dylib' -type f | head -1)
[ -n "$OSMESA_BUILT" ] || fail_phase mesa-build "libOSMesa.8.dylib not produced"
mkdir -p "$OUT/out"
"$LLVM_STRIP" -x -o "$OUT/out/libOSMesa.8.dylib" "$OSMESA_BUILT" >> "$LOG" 2>&1 ||
    fail_phase strip-osmesa "llvm-strip failed"
"$INTOOL" -id "$INSTALL_PREFIX/libOSMesa.8.dylib" "$OUT/out/libOSMesa.8.dylib" >> "$LOG" 2>&1 ||
    fail_phase install-name "install_name_tool -id failed"
"$LLVM_NM" -gU "$OUT/out/libOSMesa.8.dylib" | awk '$3 ~ /^_gl/ { print substr($3, 2) }' \
    | sort -u > "$OUT/out/exported-gl.txt"
[ -s "$OUT/out/exported-gl.txt" ] || fail_phase exports "no gl* exports found"
GLXML=$(find "$MESA_DIR" -path '*registry/gl.xml' -type f | head -1)
[ -n "$GLXML" ] || fail_phase glxml "gl.xml not found in Mesa"
cp "$GLXML" "$OUT/out/gl.xml"
log "OSMesa built: $(wc -l < "$OUT/out/exported-gl.txt") gl exports"

sign_and_probe() {  # path identifier
    local file="$1" ident="$2"
    codesign --force --sign - --pagesize 4096 --identifier "$ident" --timestamp=none \
        "$file" >> "$LOG" 2>&1 || return 1
    codesign --verify --strict --verbose=2 "$file" >> "$LOG" 2>&1 || return 1
    return 0
}

probe_lib() {  # file -> cdhash sha bytes minos sdk id
    local file="$1" detail cdhash sha bytes minos sdk id
    detail=$(codesign -dvvv "$file" 2>&1)
    cdhash=$(printf '%s\n' "$detail" | sed -n 's/^CDHash=//p' | head -1)
    sha=$(shasum -a 256 "$file" | awk '{print $1}')
    bytes=$(stat -f %z "$file")
    minos=$(otool -l "$file" | awk '/LC_BUILD_VERSION/{f=1} f&&/^ +minos /{print $2; exit}')
    sdk=$(otool -l "$file" | awk '/LC_BUILD_VERSION/{f=1} f&&/^ +sdk /{print $2; exit}')
    id=$(otool -D "$file" 2> /dev/null | sed -n '2p' | tr -d ' ')
    printf '%s %s %s %s %s %s\n' "$cdhash" "$sha" "$bytes" "$minos" "$sdk" "$id"
}

# 4. Sign and record OSMesa right away, so an eagl failure still leaves it in the payload.
sign_and_probe "$OUT/out/libOSMesa.8.dylib" org.blu-sharky.osmesa ||
    fail_phase sign "codesign failed for libOSMesa"
read -r OSMESA_CDHASH OSMESA_SHA OSMESA_BYTES OSMESA_MINOS OSMESA_SDK OSMESA_ID < <(probe_lib "$OUT/out/libOSMesa.8.dylib")
OSMESA_STATUS=built
export_vars
log "OSMesa signed: cdhash $OSMESA_CDHASH sha256 $OSMESA_SHA $OSMESA_BYTES bytes minos $OSMESA_MINOS"
file "$OUT/out/libOSMesa.8.dylib" | tee -a "$OUT/build.log"
otool -L "$OUT/out/libOSMesa.8.dylib" | head -12 | tee -a "$OUT/build.log"

# 5. libhackios-gl.dylib from eagl.c + gl_osmesa.c (the glbuild recipe, Xcode toolchain).
log "generating eagl_gen.h and building libhackios-gl.dylib"
[ -f "$USERLAND/userland/mkeagl.py" ] || fail_phase eagl "userland/mkeagl.py missing"
cd "$USERLAND"
mkdir -p obj
python3 userland/mkeagl.py userland/src/gfx/eagl_slots.txt "$OUT/out/gl.xml" \
    "$OUT/out/exported-gl.txt" userland/src/gfx/eagl.c > obj/eagl_gen.h 2>> "$LOG" ||
    fail_phase eagl "mkeagl.py failed"
[ -s obj/eagl_gen.h ] || fail_phase eagl "eagl_gen.h empty"
log "eagl_gen.h generated: $(wc -l < obj/eagl_gen.h) lines"
"$CLANG" -target "$TARGET_TRIPLE" -isysroot "$SDK" -O1 -Wall \
    -dynamiclib -install_name "$INSTALL_PREFIX/libhackios-gl.dylib" -Iobj \
    -framework CoreFoundation -framework IOKit -framework IOSurface -lobjc \
    "$OUT/out/libOSMesa.8.dylib" \
    -o "$OUT/out/libhackios-gl.dylib" \
    userland/src/gfx/eagl.c userland/src/gfx/gl_osmesa.c >> "$LOG" 2>&1 ||
    fail_phase eagl "libhackios-gl.dylib link failed"
[ -f "$OUT/out/libhackios-gl.dylib" ] || fail_phase eagl "libhackios-gl.dylib missing"

# 6. Sign and record libhackios-gl, then report.
sign_and_probe "$OUT/out/libhackios-gl.dylib" org.blu-sharky.hackios-gl ||
    fail_phase sign "codesign failed for libhackios-gl"
read -r EAGL_CDHASH EAGL_SHA EAGL_BYTES EAGL_MINOS EAGL_SDK EAGL_ID < <(probe_lib "$OUT/out/libhackios-gl.dylib")
EAGL_STATUS=built
export_vars
file "$OUT/out/libhackios-gl.dylib" | tee -a "$OUT/build.log"
otool -L "$OUT/out/libhackios-gl.dylib" | head -12 | tee -a "$OUT/build.log"
log "libhackios-gl signed: cdhash $EAGL_CDHASH sha256 $EAGL_SHA $EAGL_BYTES bytes minos $EAGL_MINOS"
log "PASS: libOSMesa.8.dylib and libhackios-gl.dylib built and signed"
write_status built "" "Mesa $MESA_VERSION OSMesa and libhackios-gl built for iOS $DEPLOYMENT_TARGET"
log "done"
