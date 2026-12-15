#!/bin/bash
# SPDX-License-Identifier: MIT
#
# Build and ad-hoc sign libhackios.dylib (the GPU/display hooks of the HackiOS userland
# inject.c) for iOS 16.5 / arm64:
#   scripts/hackios-inject-gpu.c  -- derived from hackios-xnu-userland pin d2b9ab37
#                                    userland/src/inject/inject.c (GPU/display part only)
#   build/inject/addons/libhackios.dylib
#     install_name /System/Library/Extensions/libhackios.dylib, 4 KiB-page ad-hoc
#   build/inject/out/libhackios.json  (cdhash/sha256/minos/sdk/otool/source verification)
#
# Tolerant like the other CI scripts: a failure writes status/step/detail and exits 0 so
# the artifact still carries the evidence; nothing is reported built without a verified file.
set -uo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
OUT="$ROOT/build/inject"
LOGS="$OUT/logs"
SRC="$ROOT/scripts/hackios-inject-gpu.c"
TARGET="${INJECT_TARGET:-arm64-apple-ios${IPHONEOS_DEPLOYMENT_TARGET:-16.5}}"
INSTALL_NAME="${INJECT_INSTALL_NAME:-/System/Library/Extensions/libhackios.dylib}"
IDENTIFIER="${INJECT_IDENTIFIER:-org.blu-sharky.hackios}"
UPSTREAM_SHA_EXPECTED="${UPSTREAM_SHA_EXPECTED:-5ea901f3bda7178368529c67ffce8c29b45d6f89fe30f8b4f44b1321cfd56c69}"
UPSTREAM_INJECT="${UPSTREAM_INJECT:-}"
LOGS_PATCH="${ROOT}/scripts/hackios-inject-logs.patch"
LOGS_PATCH_SHA_EXPECTED="${LOGS_PATCH_SHA_EXPECTED:-bd0a8937159eb92210a1c7a208354498a9c4d8f62fd02a91ee71525ea2ae8437}"
LOG="$LOGS/inject.log"
mkdir -p "$OUT/out" "$OUT/addons" "$LOGS"
: > "$LOG"

log() { echo "[inject] $*" | tee -a "$LOG"; }

write_status() {  # status step detail
    STATUS="$1" STEP_NAME="$2" DETAIL="$3" python3 - "$OUT/out/libhackios.json" <<'PY'
import json, os, sys
data = {
    "status": os.environ["STATUS"],
    "step": os.environ.get("STEP_NAME", ""),
    "detail": os.environ.get("DETAIL", ""),
    "source_file": "scripts/hackios-inject-gpu.c",
    "source_sha256": os.environ.get("SOURCE_SHA", ""),
    "source_origin": ("hackios-xnu-userland @ d2b9ab37b490637f56324c19242b09f3fca2c081 "
                      "userland/src/inject/inject.c + ufs279 unconditional-log patch "
                      "scripts/hackios-inject-logs.patch, GPU/display part only "
                      "(no HID/touch/SpringBoard hooks)"),
    "logs_patch": {
        "file": "scripts/hackios-inject-logs.patch",
        "sha256": os.environ.get("LOGS_PATCH_SHA", ""),
        "sha256_expected": os.environ.get("LOGS_PATCH_SHA_EXPECTED", ""),
        "verified": os.environ.get("LOGS_PATCH_VERIFIED", "false") == "true",
    },
    "upstream_inject_sha256": os.environ.get("UPSTREAM_SHA", ""),
    "upstream_inject_sha256_expected": os.environ.get("UPSTREAM_SHA_EXPECTED", ""),
    "upstream_inject_verified": os.environ.get("UPSTREAM_VERIFIED", "false") == "true",
    "source_checks": {
        "has__detectDisplays": os.environ.get("CHK_DETECT", "false") == "true",
        "has__MTL_DEVICE_ARRAY": os.environ.get("CHK_MTL", "false") == "true",
        "has_EAGLServer_vtable": os.environ.get("CHK_EAGL", "false") == "true",
        "has_VT_GLES_CONTEXT": os.environ.get("CHK_GLES", "false") == "true",
        "has_20F66": os.environ.get("CHK_20F66", "false") == "true",
        "has_camtl": os.environ.get("CHK_CAMTL", "false") == "true",
        "has_ca_vbl": os.environ.get("CHK_CAVBL", "false") == "true",
        "has_caenv": os.environ.get("CHK_CAENV", "false") == "true",
        "has_gl": os.environ.get("CHK_GL", "false") == "true",
        "no_HID_or_input": os.environ.get("CHK_NOHID", "false") == "true",
        "no_SpringBoard_hooks": os.environ.get("CHK_NOSB", "false") == "true",
        "has_ufs279_logs": os.environ.get("CHK_LOGS", "false") == "true",
    },
    "target": os.environ.get("TARGET", ""),
    "xcode": os.environ.get("XCODE_VERSION", ""),
    "iphoneos_sdk": os.environ.get("SDK_VERSION", ""),
    "build_command": "bash scripts/build-hackios-inject-ci.sh",
    "libhackios": {
        "status": os.environ.get("LIB_STATUS", "missing"),
        "file": "addons/libhackios.dylib" if os.environ.get("LIB_STATUS") == "built" else "",
        "install_name": os.environ.get("LIB_ID", ""),
        "cdhash": os.environ.get("LIB_CDHASH", ""),
        "cdhash_full": os.environ.get("LIB_CDHASH_FULL", ""),
        "sha256": os.environ.get("LIB_SHA", ""),
        "bytes": os.environ.get("LIB_BYTES", ""),
        "minos": os.environ.get("LIB_MINOS", ""),
        "sdk": os.environ.get("LIB_SDK", ""),
        "otool_l": os.environ.get("LIB_OTOOL_L", "").splitlines(),
    },
    "log": "logs/inject.log",
}
json.dump(data, open(sys.argv[1], "w", encoding="utf-8"), indent=2)
open(sys.argv[1], "a").write("\n")
PY
}

export_vars() {
    export SOURCE_SHA UPSTREAM_SHA UPSTREAM_SHA_EXPECTED UPSTREAM_VERIFIED
    export LOGS_PATCH_SHA LOGS_PATCH_SHA_EXPECTED LOGS_PATCH_VERIFIED
    export CHK_DETECT CHK_MTL CHK_EAGL CHK_GLES CHK_20F66 CHK_CAMTL CHK_CAVBL CHK_CAENV CHK_GL CHK_NOHID CHK_NOSB CHK_LOGS
    export TARGET XCODE_VERSION SDK_VERSION LIB_STATUS LIB_ID LIB_CDHASH LIB_CDHASH_FULL LIB_SHA LIB_BYTES
    export LIB_MINOS LIB_SDK LIB_OTOOL_L
}

fail_phase() {  # step detail
    export_vars
    log "FAILED at $1: $2"
    tail -n 80 "$LOG" >> "$OUT/build.log" 2> /dev/null || true
    write_status failed "$1" "$2"
    exit 0
}

LIB_STATUS=missing
SOURCE_SHA=""
UPSTREAM_SHA=""
UPSTREAM_VERIFIED=false
LOGS_PATCH_SHA=""
LOGS_PATCH_VERIFIED=false
CHK_DETECT=false; CHK_MTL=false; CHK_EAGL=false; CHK_GLES=false; CHK_20F66=false
CHK_CAMTL=false; CHK_CAVBL=false; CHK_CAENV=false; CHK_GL=false; CHK_NOHID=false; CHK_NOSB=false
CHK_LOGS=false
LIB_ID=""; LIB_CDHASH=""; LIB_CDHASH_FULL=""; LIB_SHA=""; LIB_BYTES=""; LIB_MINOS=""; LIB_SDK=""; LIB_OTOOL_L=""

XCODE_VERSION=$(xcodebuild -version 2> /dev/null | tr '\n' ' ')
SDK=$(xcrun --sdk iphoneos --show-sdk-path 2> /dev/null || true)
SDK_VERSION=$(xcrun --sdk iphoneos --show-sdk-version 2> /dev/null || echo unknown)
CLANG=$(xcrun --sdk iphoneos --find clang 2> /dev/null || true)
[ -n "$SDK" ] && [ -x "$CLANG" ] || fail_phase sdk "iPhoneOS SDK/clang not found"
[ -f "$SRC" ] || fail_phase source "missing $SRC"
SOURCE_SHA=$(shasum -a 256 "$SRC" | awk '{print $1}')

# Source provenance: pinned upstream inject.c and the hook/absence checks.
if [ -n "$UPSTREAM_INJECT" ] && [ -f "$UPSTREAM_INJECT" ]; then
    UPSTREAM_SHA=$(shasum -a 256 "$UPSTREAM_INJECT" | awk '{print $1}')
    if [ "$UPSTREAM_SHA" = "$UPSTREAM_SHA_EXPECTED" ]; then
        UPSTREAM_VERIFIED=true
    else
        log "upstream inject.c sha256 $UPSTREAM_SHA != expected $UPSTREAM_SHA_EXPECTED"
    fi
fi
if [ -f "$LOGS_PATCH" ]; then
    LOGS_PATCH_SHA=$(shasum -a 256 "$LOGS_PATCH" | awk '{print $1}')
    if [ "$LOGS_PATCH_SHA" = "$LOGS_PATCH_SHA_EXPECTED" ]; then
        LOGS_PATCH_VERIFIED=true
    else
        log "logs patch sha256 $LOGS_PATCH_SHA != expected $LOGS_PATCH_SHA_EXPECTED"
    fi
fi
grep -q '_detectDisplays' "$SRC" && CHK_DETECT=true
grep -q 'MTL_DEVICE_ARRAY' "$SRC" && CHK_MTL=true
grep -q 'VT_EAGL_SERVER' "$SRC" && grep -q 'EAGLServer' "$SRC" && CHK_EAGL=true
grep -q 'VT_GLES_CONTEXT' "$SRC" && CHK_GLES=true
grep -q '20F66' "$SRC" && grep -q 'iPhone10,3' "$SRC" && CHK_20F66=true
grep -q 'camtl=1' "$SRC" && CHK_CAMTL=true
grep -q 'ca_vbl=1' "$SRC" && CHK_CAVBL=true
grep -q 'caenv=' "$SRC" && CHK_CAENV=true
grep -q '"gl="' "$SRC" && CHK_GL=true
# The code part must not contain input/HID/SpringBoard injection (the header comment
# mentions what was omitted; check after stripping block comments).
CODE_ONLY=$(python3 - "$SRC" <<'PY'
import re, sys
text = open(sys.argv[1], encoding="utf-8").read()
text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
text = re.sub(r"//[^\n]*", "", text)
sys.stdout.write(text)
PY
)
printf '%s' "$CODE_ONLY" | grep -Eq 'IOHIDEvent|inject_touch|input_start|watch_window_server_loop|annibale_input' ||
    CHK_NOHID=true
printf '%s' "$CODE_ONLY" | grep -Eq 'SBSLockScreenService|SpringBoard' && CHK_NOSB=false || CHK_NOSB=true
# ufs279: the unconditional log probes must all be present in the source.
CHK_LOGS=true
while IFS= read -r probe; do
    [ -n "$probe" ] || continue
    grep -Fq "$probe" "$SRC" || CHK_LOGS=false
done <<'PROBES'
annibale: EAGLServer::renderer CALLED failed=%d
annibale: _detectDisplays CALLED once=%d
annibale: _detectDisplays hook probe cls=%p method=%p impl=%#lx expected=%#lx
annibale: _detectDisplays hook INSTALLED
annibale: opengl_es: path=%s access=%d
annibale: opengl_es: wanted=%d gl_loaded=%d
annibale: opengl_es: dlopen %s OK
annibale: init pid=%d name=%s
annibale: shared-cache base=%p slide=%#lx
PROBES
log "source checks: detect=$CHK_DETECT mtl=$CHK_MTL eagl=$CHK_EAGL gles=$CHK_GLES 20F66=$CHK_20F66 camtl=$CHK_CAMTL ca_vbl=$CHK_CAVBL caenv=$CHK_CAENV gl=$CHK_GL nohid=$CHK_NOHID nosb=$CHK_NOSB logs=$CHK_LOGS upstream=$UPSTREAM_VERIFIED logspatch=$LOGS_PATCH_VERIFIED"

log "compiling $SRC -> $OUT/out/libhackios.dylib ($TARGET)"
if ! "$CLANG" -target "$TARGET" -isysroot "$SDK" -O1 -Wall -Wextra -Wno-unused-parameter \
        -Wno-deprecated-declarations -Wno-unused-function \
        -dynamiclib -install_name "$INSTALL_NAME" \
        -framework CoreFoundation -framework IOKit -lobjc \
        -o "$OUT/out/libhackios.dylib" "$SRC" >> "$LOG" 2>&1; then
    fail_phase compile "clang failed (see logs/inject.log)"
fi
LIB="$OUT/out/libhackios.dylib"
[ -f "$LIB" ] || fail_phase compile "libhackios.dylib not produced"
[ "$(lipo -archs "$LIB")" = "arm64" ] || fail_phase compile "lipo reports $(lipo -archs "$LIB")"

log "signing $LIB (ad-hoc, 4 KiB pages, identifier $IDENTIFIER)"
if ! codesign --force --sign - --pagesize 4096 --identifier "$IDENTIFIER" --timestamp=none "$LIB" >> "$LOG" 2>&1; then
    fail_phase sign "codesign failed"
fi
codesign --verify --strict --verbose=2 "$LIB" >> "$LOG" 2>&1 || fail_phase verify "codesign --verify failed"
cp "$LIB" "$OUT/addons/libhackios.dylib"

DETAIL=$(codesign -dvvv "$LIB" 2>&1)
LIB_CDHASH=$(printf '%s\n' "$DETAIL" | sed -n 's/^CDHash=//p' | head -1)
LIB_CDHASH_FULL=$(printf '%s\n' "$DETAIL" | sed -n 's/^CandidateCDHashFull sha256=//p' | head -1)
LIB_SHA=$(shasum -a 256 "$LIB" | awk '{print $1}')
LIB_BYTES=$(stat -f %z "$LIB")
LIB_MINOS=$(otool -l "$LIB" | awk '/LC_BUILD_VERSION/{f=1} f&&/^ +minos /{print $2; exit}')
LIB_SDK=$(otool -l "$LIB" | awk '/LC_BUILD_VERSION/{f=1} f&&/^ +sdk /{print $2; exit}')
LIB_ID=$(otool -D "$LIB" 2> /dev/null | sed -n '2p')
LIB_OTOOL_L=$(otool -L "$LIB")
otool -L "$LIB" | tee -a "$OUT/build.log"
otool -hv "$LIB" | tee -a "$OUT/build.log"
printf '%s\n' "$DETAIL" | tee "$OUT/codesign-dvvv.txt" >> "$OUT/build.log"

if [ "$LIB_MINOS" != "${IPHONEOS_DEPLOYMENT_TARGET:-16.5}" ] || [ -z "$LIB_CDHASH" ]; then
    fail_phase verify "unexpected minos '$LIB_MINOS' or empty cdhash '$LIB_CDHASH'"
fi
LIB_STATUS=built
export_vars
write_status built "" "libhackios.dylib built and signed for iOS ${IPHONEOS_DEPLOYMENT_TARGET:-16.5}"
log "PASS: libhackios.dylib cdhash=$LIB_CDHASH sha256=$LIB_SHA bytes=$LIB_BYTES minos=$LIB_MINOS id=$LIB_ID"
log "done"
