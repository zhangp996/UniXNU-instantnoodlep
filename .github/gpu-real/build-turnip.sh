#!/bin/bash
# SPDX-License-Identifier: MIT
#
# Attempt the *official* UniXNU Turnip recipe on the macOS runner:
#   - clone UniXNU at a pinned commit and its drivers/Adreno740 submodule (NativeAdrenoABI.h)
#   - fetch Mesa at the commit in scripts/data/adreno-compiler-inputs.json (sparse checkout
#     of the directories that file lists), verify the commit, apply patches/mesa/* in order
#   - install bison/glslang + a meson venv, retarget the official --target ios triple from
#     arm64-apple-ios17.0 to arm64-apple-ios16.5 (this device is iOS 16.5; the only
#     deviation, recorded in the status), then run build-turnip-darwin.py --target ios
#   - sign the resulting libvulkan_freedreno.dylib ad-hoc with 4 KiB pages
#
# It is tolerant on purpose: when a dependency is missing or Mesa fails, it writes
# build/gpu-real/turnip.json with status=failed, the failing step, command and the tail of
# the build log, then exits 0 so the workflow uploads the evidence. It never invents a
# dylib: the package step only embeds a dylib that exists and passes codesign.
#
# Outputs (under build/gpu-real/):
#   turnip.json, pins.json, logs/turnip.log, libvulkan_freedreno.dylib (on success)
set -uo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
OUT="$ROOT/build/gpu-real"
LOGS="$OUT/logs"
WORK="$OUT/work"
UNIXNU="$WORK/unixnu"
MESA="$UNIXNU/.cache/mesa-work"
VENV="$UNIXNU/.cache/mesa-venv"
TARGET_TRIPLE="arm64-apple-ios${IPHONEOS_DEPLOYMENT_TARGET:-16.5}"
UNIXNU_REPO="https://github.com/UniXNU/UniXNU.git"
BUILD_LOG="$LOGS/turnip.log"
mkdir -p "$OUT" "$LOGS" "$WORK"
: > "$BUILD_LOG"

export HOMEBREW_NO_AUTO_UPDATE=1 HOMEBREW_NO_INSTALL_CLEANUP=1 HOMEBREW_NO_ENV_HINTS=1

log() { echo "[turnip] $*" | tee -a "$OUT/build.log"; }

write_status() {  # status step detail
    STATUS="$1" STEP_NAME="$2" DETAIL="$3" python3 - "$OUT/turnip.json" <<'PY'
import json, os, sys
data = {
    "status": os.environ["STATUS"],
    "step": os.environ.get("STEP_NAME", ""),
    "detail": os.environ.get("DETAIL", ""),
    "unixnu_repository": os.environ.get("UNIXNU_REPO", ""),
    "unixnu_commit": os.environ.get("UNIXNU_COMMIT", ""),
    "mesa_repository_pin": os.environ.get("MESA_REPO", ""),
    "mesa_mirror_pin": os.environ.get("MESA_MIRROR", ""),
    "mesa_repository_used": os.environ.get("MESA_URL_USED", ""),
    "mesa_commit": os.environ.get("MESA_COMMIT", ""),
    "mesa_tree_pin": os.environ.get("MESA_TREE", ""),
    "mesa_version": os.environ.get("MESA_VERSION", ""),
    "target_triple": os.environ.get("TARGET_TRIPLE", ""),
    "official_target_triple": "arm64-apple-ios17.0",
    "patches_total": int(os.environ.get("PATCHES_TOTAL", "0")),
    "patches_applied": int(os.environ.get("PATCHES_APPLIED", "0")),
    "build_command": os.environ.get("BUILD_COMMAND", ""),
    "meson_version": os.environ.get("MESON_VERSION", ""),
    "bison": os.environ.get("BISON_PATH", ""),
    "glslang": os.environ.get("GLSLANG_PATH", ""),
    "xcode": os.environ.get("XCODE_VERSION", ""),
    "iphoneos_sdk": os.environ.get("SDK_VERSION", ""),
    "dylib": os.environ.get("DYLIB_PATH", ""),
    "dylib_sha256": os.environ.get("DYLIB_SHA", ""),
    "dylib_cdhash": os.environ.get("DYLIB_CDHASH", ""),
    "dylib_cdhash_full": os.environ.get("DYLIB_CDHASH_FULL", ""),
    "dylib_minos": os.environ.get("DYLIB_MINOS", ""),
    "dylib_sdk": os.environ.get("DYLIB_SDK", ""),
    "dylib_bytes": os.environ.get("DYLIB_BYTES", ""),
    "log": "logs/turnip.log",
}
here = os.path.dirname(os.path.abspath(sys.argv[1]))
slices = {}
for name in sorted(os.listdir(here)):
    if name.startswith("slice-") and name.endswith(".json"):
        slug = name[len("slice-"):-len(".json")]
        try:
            slices[slug] = json.load(open(os.path.join(here, name), encoding="utf-8"))
        except (OSError, ValueError):
            pass
data["slices"] = slices
with open(sys.argv[1], "w", encoding="utf-8") as handle:
    json.dump(data, handle, indent=2)
    handle.write("\n")
PY
}

export_vars() {
    export UNIXNU_COMMIT MESA_REPO MESA_MIRROR MESA_COMMIT MESA_TREE PATCHES_TOTAL
    export PATCHES_APPLIED MESON_VERSION BISON_PATH GLSLANG_PATH XCODE_VERSION SDK_VERSION
    export MESA_VERSION TARGET_TRIPLE MESA_URL_USED BUILD_COMMAND
    export DYLIB_PATH DYLIB_SHA DYLIB_CDHASH DYLIB_CDHASH_FULL DYLIB_MINOS DYLIB_SDK DYLIB_BYTES
}

collect_mesa_logs() {
    for name in mesa-tu-ios-configure.log mesa-tu-ios-build.log; do
        if [ -f "$UNIXNU/.cache/$name" ]; then
            cp "$UNIXNU/.cache/$name" "$LOGS/$name" || true
        fi
    done
}

fail_step() {  # step detail
    export_vars
    collect_mesa_logs
    log "FAILED at $1: $2"
    tail -n 120 "$BUILD_LOG" >> "$OUT/build.log"
    write_status failed "$1" "$2"
    exit 0
}

XCODE_VERSION=$(xcodebuild -version 2>/dev/null | tr '\n' ' ')
SDK_VERSION=$(xcrun --sdk iphoneos --show-sdk-version 2>/dev/null || echo unknown)

# 1. UniXNU checkout (scripts + Mesa patches + ABI headers), pinned by the commit we see.
log "cloning $UNIXNU_REPO"
for attempt in 1 2 3; do
    rm -rf "$UNIXNU"
    if git clone --depth 1 "$UNIXNU_REPO" "$UNIXNU" >> "$BUILD_LOG" 2>&1; then break; fi
    sleep 10
done
[ -d "$UNIXNU/.git" ] || fail_step clone-unixnu "git clone $UNIXNU_REPO failed"
UNIXNU_COMMIT=$(git -C "$UNIXNU" rev-parse HEAD)
log "UniXNU commit $UNIXNU_COMMIT"

log "initialising drivers/Adreno740 (NativeAdrenoABI.h)"
if ! git -C "$UNIXNU" submodule update --init --depth 1 drivers/Adreno740 >> "$BUILD_LOG" 2>&1; then
    fail_step submodule-adreno740 "submodule update drivers/Adreno740 failed"
fi
[ -f "$UNIXNU/drivers/Adreno740/NativeAdrenoABI.h" ] ||
    fail_step submodule-adreno740 "NativeAdrenoABI.h missing after submodule update"

# 2. Pins from the UniXNU tree itself.
PINS_FILE="$UNIXNU/scripts/data/adreno-compiler-inputs.json"
[ -f "$PINS_FILE" ] || fail_step pins "missing $PINS_FILE"
python3 - "$PINS_FILE" "$OUT" <<'PY' || fail_step pins "could not read pins"
import json, os, sys
pins_path, out_dir = sys.argv[1], sys.argv[2]
p = json.load(open(pins_path))
mesa = p["mesa"]
open(os.path.join(out_dir, "mesa-sparse.txt"), "w").write(
    "\n".join(mesa["sparse_directories"]) + "\n")
open(os.path.join(out_dir, "mesa-patches.txt"), "w").write("\n".join(p["patches"]) + "\n")
json.dump({"mesa": {k: mesa.get(k) for k in ("repository", "mirror", "commit", "tree")},
           "patches": p["patches"]}, open(os.path.join(out_dir, "pins.json"), "w"), indent=2)
PY
MESA_REPO=$(python3 -c "import json;print(json.load(open('$PINS_FILE'))['mesa']['repository'])")
MESA_MIRROR=$(python3 -c "import json;print(json.load(open('$PINS_FILE'))['mesa'].get('mirror',''))")
MESA_COMMIT=$(python3 -c "import json;print(json.load(open('$PINS_FILE'))['mesa']['commit'])")
MESA_TREE=$(python3 -c "import json;print(json.load(open('$PINS_FILE'))['mesa'].get('tree',''))")
PATCHES_TOTAL=$(wc -l < "$OUT/mesa-patches.txt" | tr -d ' ')
SPARSE_DIRS=()
while IFS= read -r line; do [ -n "$line" ] && SPARSE_DIRS+=("$line"); done < "$OUT/mesa-sparse.txt"
PATCHES=()
while IFS= read -r line; do [ -n "$line" ] && PATCHES+=("$line"); done < "$OUT/mesa-patches.txt"
log "Mesa pin $MESA_COMMIT (tree $MESA_TREE), $PATCHES_TOTAL patches, ${#SPARSE_DIRS[@]} sparse dirs"

# 3. Mesa source at the pinned commit (blob-filtered, then sparse checkout).
log "fetching Mesa $MESA_COMMIT"
rm -rf "$MESA"
mkdir -p "$MESA"
git -C "$MESA" init -q || fail_step fetch-mesa "git init failed"
for url in "$MESA_MIRROR" "$MESA_REPO"; do
    [ -n "$url" ] || continue
    git -C "$MESA" remote remove origin 2> /dev/null
    git -C "$MESA" remote add origin "$url"
    if git -C "$MESA" fetch --depth 1 --filter=blob:none origin "$MESA_COMMIT" >> "$BUILD_LOG" 2>&1; then
        MESA_URL_USED="$url"
        break
    fi
    log "fetch from $url failed"
done
[ -n "${MESA_URL_USED:-}" ] || fail_step fetch-mesa "could not fetch $MESA_COMMIT (tried mirror and repository)"
git -C "$MESA" config core.autocrlf false
git -C "$MESA" config core.eol lf
git -C "$MESA" config advice.detachedHead false
git -C "$MESA" sparse-checkout init --no-cone >> "$BUILD_LOG" 2>&1 ||
    fail_step sparse "sparse-checkout init failed"
git -C "$MESA" sparse-checkout set "${SPARSE_DIRS[@]}" >> "$BUILD_LOG" 2>&1 ||
    fail_step sparse "sparse-checkout set failed"
git -C "$MESA" sparse-checkout add /meson.build /meson.options /VERSION /src/meson.build >> "$BUILD_LOG" 2>&1 ||
    fail_step sparse "could not add Mesa root files to the sparse checkout"
git -C "$MESA" checkout FETCH_HEAD >> "$BUILD_LOG" 2>&1 || fail_step checkout-mesa "checkout failed"
[ "$(git -C "$MESA" rev-parse HEAD)" = "$MESA_COMMIT" ] || fail_step checkout-mesa "HEAD does not match the pin"
MESA_VERSION=$(cat "$MESA/VERSION" 2> /dev/null || echo unknown)
log "Mesa $MESA_VERSION checked out from $MESA_URL_USED"

# 4. Apply patches/mesa/* in the order the pins file lists.
log "applying $PATCHES_TOTAL Mesa patches"
PATCHES_APPLIED=0
for patch in "${PATCHES[@]}"; do
    [ -f "$UNIXNU/$patch" ] || fail_step apply-patches "patch file missing: $patch"
    if ! git -C "$MESA" apply "$UNIXNU/$patch" >> "$BUILD_LOG" 2>&1; then
        git -C "$MESA" apply --check -v "$UNIXNU/$patch" >> "$BUILD_LOG" 2>&1
        fail_step apply-patches "failed patch: $patch"
    fi
    PATCHES_APPLIED=$((PATCHES_APPLIED + 1))
done
log "applied $PATCHES_APPLIED patches"

# 5. Toolchain: bison 3.8+, glslangValidator, meson venv.
log "installing bison/glslang and the meson venv"
if ! brew install bison glslang >> "$BUILD_LOG" 2>&1; then
    fail_step tools "brew install bison glslang failed"
fi
export PATH="/opt/homebrew/opt/bison/bin:/opt/homebrew/bin:${HOMEBREW_PREFIX:-/opt/homebrew}/bin:$PATH"
BISON_PATH=$(command -v bison || true)
[ -n "$BISON_PATH" ] || BISON_PATH=/opt/homebrew/opt/bison/bin/bison
[ -x "$BISON_PATH" ] || fail_step tools "bison not found after brew install"
GLSLANG_PATH=$(command -v glslangValidator || true)
[ -n "$GLSLANG_PATH" ] || fail_step tools "glslangValidator not found after brew install glslang"
"$BISON_PATH" --version | head -1 >> "$BUILD_LOG" 2>&1
"$GLSLANG_PATH" --version | head -1 >> "$BUILD_LOG" 2>&1

rm -rf "$VENV"
python3 -m venv "$VENV" >> "$BUILD_LOG" 2>&1 || fail_step venv "python3 -m venv failed"
"$VENV/bin/python3" -m pip install --disable-pip-version-check --upgrade pip >> "$BUILD_LOG" 2>&1 || true
if ! "$VENV/bin/pip" install --disable-pip-version-check meson ninja mako pyyaml packaging jinja2 >> "$BUILD_LOG" 2>&1; then
    fail_step venv "pip install (meson/ninja/mako/pyyaml) failed"
fi
MESON_VERSION=$("$VENV/bin/meson" --version 2> /dev/null || echo unknown)
export PATH="$VENV/bin:$PATH"
command -v ninja >> "$BUILD_LOG" 2>&1 || fail_step venv "ninja not on PATH"

# 6. Build one dylib per slice: arm64 and arm64e, both retargeted to iOS 16.5.
# The official --target ios triple is arm64-apple-ios17.0; this device is 16.5.  The
# arm64e slice is the same recipe with arm64e-apple-ios16.5 (the render server's slice).
SLICES=(arm64 arm64e)
TRIPLES=(arm64-apple-ios16.5 arm64e-apple-ios16.5)
BUILD_COMMAND="python3 scripts/build-turnip-darwin-<arch>.py --target ios (arm64: arm64-apple-ios16.5, arm64e: arm64e-apple-ios16.5)"
BUILT_SLICES=0
FAILED_SLICES=0

slice_fail() {  # arch triple detail
    local arch="$1" triple="$2" detail="$3"
    cp "$UNIXNU/.cache/mesa-tu-ios-configure.log" "$LOGS/mesa-tu-ios-configure-$arch.log" 2> /dev/null || true
    cp "$UNIXNU/.cache/mesa-tu-ios-build.log" "$LOGS/mesa-tu-ios-build-$arch.log" 2> /dev/null || true
    python3 - "$OUT/slice-$arch.json" "$arch" "$triple" "$detail" <<'PY'
import json, sys
path, arch, triple, detail = sys.argv[1:5]
json.dump({"status": "failed", "arch": arch, "triple": triple, "detail": detail,
           "log": "logs/turnip-%s.log" % arch}, open(path, "w", encoding="utf-8"), indent=2)
open(path, "a").write("\n")
PY
    FAILED_SLICES=$((FAILED_SLICES + 1))
    log "slice $arch failed: $detail"
}

for index in 0 1; do
    arch="${SLICES[$index]}"
    triple="${TRIPLES[$index]}"
    slice_log="$LOGS/turnip-$arch.log"
    retargeted="$UNIXNU/scripts/build-turnip-darwin-$arch.py"
    log "building Turnip for $arch ($triple)"
    cp "$UNIXNU/scripts/build-turnip-darwin.py" "$retargeted" 2> /dev/null ||
        { slice_fail "$arch" "$triple" "copy of the official script failed"; continue; }
    if ! python3 - "$retargeted" "$triple" <<'PY'
import sys
path, triple = sys.argv[1], sys.argv[2]
source = open(path).read()
patched = source.replace("'ios': 'arm64-apple-ios17.0'", "'ios': %r" % triple)
if patched == source:
    sys.exit("the official 'ios' triple was not found; the upstream script changed")
open(path, "w").write(patched)
PY
    then
        slice_fail "$arch" "$triple" "could not rewrite the official 'ios' triple"
        continue
    fi
    # Fresh build dir and logs: the two slices share the patched Mesa source but not the
    # build tree, so a reconfigure is required between them.
    rm -rf "$UNIXNU/build/mesa-tu-ios" "$UNIXNU/.cache"/mesa-tu-ios-*.log
    (cd "$UNIXNU" && python3 "scripts/build-turnip-darwin-$arch.py" --target ios) >> "$slice_log" 2>&1
    if [ $? -ne 0 ]; then
        slice_fail "$arch" "$triple" "build-turnip-darwin-$arch.py --target ios failed"
        continue
    fi
    dylib="$UNIXNU/build/mesa-tu-ios/src/freedreno/vulkan/libvulkan_freedreno.dylib"
    if [ ! -f "$dylib" ]; then
        slice_fail "$arch" "$triple" "dylib missing after the build"
        continue
    fi
    if ! codesign --force --sign - --pagesize 4096 --identifier org.blu-sharky.turnip             --timestamp=none "$dylib" >> "$slice_log" 2>&1; then
        slice_fail "$arch" "$triple" "codesign failed"
        continue
    fi
    codesign --verify --strict --verbose=2 "$dylib" >> "$slice_log" 2>&1 ||
        { slice_fail "$arch" "$triple" "codesign --verify failed"; continue; }
    cp "$dylib" "$OUT/libvulkan_freedreno-$arch.dylib" ||
        { slice_fail "$arch" "$triple" "copy to the payload dir failed"; continue; }
    cp "$UNIXNU/.cache/mesa-tu-ios-configure.log" "$LOGS/mesa-tu-ios-configure-$arch.log" 2> /dev/null || true
    cp "$UNIXNU/.cache/mesa-tu-ios-build.log" "$LOGS/mesa-tu-ios-build-$arch.log" 2> /dev/null || true
    python3 - "$OUT/slice-$arch.json" "$arch" "$triple" "$OUT/libvulkan_freedreno-$arch.dylib" <<'PY'
import json, os, re, subprocess, sys
path, arch, triple, dylib = sys.argv[1:5]

def read(*cmd):
    result = subprocess.run(cmd, text=True, capture_output=True)
    return result.stdout + result.stderr

detail = read("codesign", "-dvvv", dylib)
short = re.search(r"^CDHash=([0-9a-f]+)$", detail, re.MULTILINE)
full = re.search(r"^CandidateCDHashFull sha256=([0-9a-f]+)$", detail, re.MULTILINE)
otool = read("otool", "-l", dylib)
minos = re.search(r"^ +minos (\S+)", otool, re.MULTILINE)
sdk = re.search(r"^ +sdk (\S+)", otool, re.MULTILINE)
json.dump({
    "status": "built", "arch": arch, "triple": triple, "dylib": os.path.basename(dylib),
    "cdhash": short.group(1) if short else "",
    "cdhash_full": full.group(1) if full else "",
    "sha256": read("shasum", "-a", "256", dylib).split()[0],
    "bytes": os.path.getsize(dylib),
    "minos": minos.group(1) if minos else "",
    "sdk": sdk.group(1) if sdk else "",
    "log": "logs/turnip-%s.log" % arch,
}, open(path, "w", encoding="utf-8"), indent=2)
open(path, "a").write("\n")
PY
    BUILT_SLICES=$((BUILT_SLICES + 1))
    log "slice $arch built: $dylib"
done

if [ "$FAILED_SLICES" -ne 0 ]; then
    export_vars
    write_status failed "mesa-build" "$FAILED_SLICES slice(s) failed; see turnip.json slices"
    log "done with failures"
    exit 0
fi

DYLIB_PATH="$OUT/libvulkan_freedreno-arm64.dylib"
collect_mesa_logs
export_vars
write_status built "" "turnip dylibs built and signed for arm64 and arm64e"
log "done"
