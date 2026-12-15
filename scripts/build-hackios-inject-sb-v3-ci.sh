#!/bin/bash
# SPDX-License-Identifier: MIT
#
# ufs292: build and ad-hoc sign libhackios-sb v3 (SpringBoard display/activation inject,
# constructor crash fix):
#   scripts/hackios-inject-sb-v3.c -- module hooks + CFPreferences + bootarg + dispatch_after
#   only in the constructor (no UIScreen/mainScreen call there); UIScreen geometry and
#   lock-screen state logs deferred to the main queue at t+5s and t+10s with @try/@catch;
#   SBLockdownManager activate (state=2) / SBSetupManager reason 0 CALLED logs; snapshot
#   JPEG/PNG +_outputFormatForSnapshot:; BSUIVibrancyEffectViewDisabled=YES; unlock retry
#   1 s x up to 120; autounlock=0 opt-out. No HID/media/cellular/tweaks/battery hooks.
#
#   build/sb-inject/addons/libhackios-sb.dylib
#     arm64 iOS 16.5, -fblocks -fobjc-exceptions -dynamiclib, -framework Foundation
#     -framework CoreFoundation -framework UIKit -framework CoreGraphics,
#     install_name /System/Library/Extensions/libhackios-sb.dylib, ad-hoc 4 KiB codesign
#     with identifier com.apple.SpringBoard
#   build/sb-inject/out/libhackios-sb.json   cdhash/sha256/size/minos/sdk/otool/checks
#
# Tolerant: a failure writes status/step/detail and exits 0 so the artifact carries the
# evidence; nothing is reported built without codesign --verify --strict passing.
set -uo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
OUT="$ROOT/build/sb-inject"
LOGS="$OUT/logs"
SRC="$ROOT/scripts/hackios-inject-sb-v3.c"
INSTALL_NAME="${SB_INSTALL_NAME:-/System/Library/Extensions/libhackios-sb.dylib}"
IDENTIFIER="${SB_IDENTIFIER:-com.apple.SpringBoard}"
TARGET="${SB_TARGET:-arm64-apple-ios${IPHONEOS_DEPLOYMENT_TARGET:-16.5}}"
LOG="$LOGS/inject.log"
mkdir -p "$OUT/out" "$OUT/addons" "$LOGS"
: > "$LOG"

log() { echo "[sb-inject-v3] $*" | tee -a "$LOG"; }

write_status() {  # status step detail
    STATUS="$1" STEP_NAME="$2" DETAIL="$3" python3 - "$OUT/out/libhackios-sb.json" <<'PY'
import json, os, sys
checks = {
    "has_SBLockdownManager": os.environ.get("CHK_LOCKDOWN", "false") == "true",
    "has__setupActivationState": os.environ.get("CHK_ACTIVATION", "false") == "true",
    "has__setupActivationState_CALLED_log": os.environ.get("CHK_ACT_CALLED", "false") == "true",
    "has_0x1c4bc8dfc": os.environ.get("CHK_ADDR_ACT", "false") == "true",
    "has_SBSetupManager": os.environ.get("CHK_SETUP", "false") == "true",
    "has__setSetupRequiredReason": os.environ.get("CHK_SETUP_SEL", "false") == "true",
    "has__setSetupRequiredReason_CALLED_log": os.environ.get("CHK_SETUP_CALLED", "false") == "true",
    "has_0x1c4cdd3a4": os.environ.get("CHK_ADDR_SETUP", "false") == "true",
    "has_UIScreen_logs": os.environ.get("CHK_UISCREEN", "false") == "true",
    "has_mainScreen_nil_defense": os.environ.get("CHK_NIL_DEFENSE", "false") == "true",
    "has_try_catch_screen": os.environ.get("CHK_TRY_CATCH", "false") == "true",
    "has_bounds": os.environ.get("CHK_BOUNDS", "false") == "true",
    "has_nativeBounds": os.environ.get("CHK_NATIVEBOUNDS", "false") == "true",
    "has_scale": os.environ.get("CHK_SCALE", "false") == "true",
    "has_deferred_screen_logs_t5_t10": os.environ.get("CHK_DEFERRED_SCREEN", "false") == "true",
    "has__outputFormatForSnapshot": os.environ.get("CHK_SNAPSHOT_SEL", "false") == "true",
    "has_XBApplicationSnapshotManifestImpl": os.environ.get("CHK_SNAPSHOT_CLS", "false") == "true",
    "has_0x1f1c91480": os.environ.get("CHK_ADDR_SNAPSHOT", "false") == "true",
    "has_BSUIVibrancyEffectViewDisabled": os.environ.get("CHK_VIBRANCY", "false") == "true",
    "has_unlock_retry": os.environ.get("CHK_UNLOCK", "false") == "true",
    "has_autounlock_optout": os.environ.get("CHK_AUTOUNLOCK", "false") == "true",
    "constructor_no_uikit_sync": os.environ.get("CHK_CTOR", "false") == "true",
    "no_HID_or_touch": os.environ.get("CHK_NOHID", "false") == "true",
    "no_media_cellular_tweaks": os.environ.get("CHK_NOMEDIA", "false") == "true",
}
data = {
    "status": os.environ["STATUS"],
    "step": os.environ.get("STEP_NAME", ""),
    "detail": os.environ.get("DETAIL", ""),
    "source_file": "scripts/hackios-inject-sb-v3.c",
    "source_sha256": os.environ.get("SOURCE_SHA", ""),
    "source_origin": ("hackios inject_sb.c iOS 16.5 history pin, display/activation minimal v3 "
                      "(constructor does only runtime hooks/CFPreferences/bootarg/dispatch_after; "
                      "UIScreen and lock-screen logs deferred to main queue t+5s/t+10s with "
                      "@try/@catch; snapshot JPEG/PNG, plain vibrancy fallback, unlock retry; "
                      "no HID/touch, media, cellular/status bar, tweaks, battery hooks)"),
    "build_command": "bash scripts/build-hackios-inject-sb-v3-ci.sh",
    "build_flags": "-x objective-c -arch arm64 -miphoneos-version-min=16.5 -O2 -fblocks "
                   "-fobjc-exceptions -dynamiclib -framework Foundation -framework CoreFoundation "
                   "-framework UIKit -framework CoreGraphics -lobjc",
    "ci_adaptations": [
        "-x objective-c: the v3 source is a .c file that includes UIKit/UIKit.h, whose headers "
        "use Objective-C syntax (@class / @try / @catch); compiling it in C mode fails with "
        "'expected identifier or ('. The source hackios-inject-sb-v3.c is unchanged. "
        "-fobjc-exceptions is kept from the kernel worker's recipe.",
    ],
    "constructor_check": json.loads(os.environ.get("CTOR_CHECK", "{}") or "{}"),
    "target": os.environ.get("TARGET", ""),
    "xcode": os.environ.get("XCODE_VERSION", ""),
    "iphoneos_sdk": os.environ.get("SDK_VERSION", ""),
    "source_checks": checks,
    "library": {
        "status": os.environ.get("LIB_STATUS", "missing"),
        "file": "addons/libhackios-sb.dylib" if os.environ.get("LIB_STATUS") == "built" else "",
        "install_name": os.environ.get("LIB_ID", ""),
        "identifier": os.environ.get("LIB_IDENT", ""),
        "cdhash": os.environ.get("LIB_CDHASH", ""),
        "cdhash_full": os.environ.get("LIB_CDHASH_FULL", ""),
        "sha256": os.environ.get("LIB_SHA", ""),
        "bytes": os.environ.get("LIB_BYTES", ""),
        "minos": os.environ.get("LIB_MINOS", ""),
        "sdk": os.environ.get("LIB_SDK", ""),
        "otool_l": os.environ.get("LIB_OTOOL_L", "").splitlines(),
        "otool_hv": os.environ.get("LIB_OTOOL_HV", "").splitlines(),
    },
    "log": "logs/inject.log",
}
json.dump(data, open(sys.argv[1], "w", encoding="utf-8"), indent=2)
open(sys.argv[1], "a").write("\n")
PY
}

export_vars() {
    export SOURCE_SHA TARGET XCODE_VERSION SDK_VERSION CTOR_CHECK
    export CHK_LOCKDOWN CHK_ACTIVATION CHK_ACT_CALLED CHK_ADDR_ACT CHK_SETUP CHK_SETUP_SEL CHK_SETUP_CALLED CHK_ADDR_SETUP
    export CHK_UISCREEN CHK_NIL_DEFENSE CHK_TRY_CATCH CHK_BOUNDS CHK_NATIVEBOUNDS CHK_SCALE CHK_DEFERRED_SCREEN
    export CHK_SNAPSHOT_SEL CHK_SNAPSHOT_CLS CHK_ADDR_SNAPSHOT CHK_VIBRANCY CHK_UNLOCK CHK_AUTOUNLOCK CHK_CTOR CHK_NOHID CHK_NOMEDIA
    export LIB_STATUS LIB_ID LIB_IDENT LIB_CDHASH LIB_CDHASH_FULL LIB_SHA LIB_BYTES
    export LIB_MINOS LIB_SDK LIB_OTOOL_L LIB_OTOOL_HV
}

fail_phase() {  # step detail
    export_vars
    log "FAILED at $1: $2"
    tail -n 80 "$LOG" >> "$OUT/build.log" 2>/dev/null || true
    write_status failed "$1" "$2"
    exit 0
}

LIB_STATUS=missing
SOURCE_SHA=""; CTOR_CHECK="{}"
CHK_LOCKDOWN=false; CHK_ACTIVATION=false; CHK_ACT_CALLED=false; CHK_ADDR_ACT=false
CHK_SETUP=false; CHK_SETUP_SEL=false; CHK_SETUP_CALLED=false; CHK_ADDR_SETUP=false
CHK_UISCREEN=false; CHK_NIL_DEFENSE=false; CHK_TRY_CATCH=false; CHK_BOUNDS=false
CHK_NATIVEBOUNDS=false; CHK_SCALE=false; CHK_DEFERRED_SCREEN=false
CHK_SNAPSHOT_SEL=false; CHK_SNAPSHOT_CLS=false; CHK_ADDR_SNAPSHOT=false; CHK_VIBRANCY=false
CHK_UNLOCK=false; CHK_AUTOUNLOCK=false; CHK_CTOR=false; CHK_NOHID=false; CHK_NOMEDIA=false
LIB_ID=""; LIB_IDENT=""; LIB_CDHASH=""; LIB_CDHASH_FULL=""; LIB_SHA=""; LIB_BYTES=""; LIB_MINOS=""; LIB_SDK=""
LIB_OTOOL_L=""; LIB_OTOOL_HV=""

XCODE_VERSION=$(xcodebuild -version 2>/dev/null | tr '\n' ' ')
CLANG=$(xcrun -sdk iphoneos --find clang 2>/dev/null || true)
SDK=$(xcrun --sdk iphoneos --show-sdk-path 2>/dev/null || true)
SDK_VERSION=$(xcrun --sdk iphoneos --show-sdk-version 2>/dev/null || echo unknown)
[ -n "$CLANG" ] && [ -x "$CLANG" ] || fail_phase sdk "iPhoneOS clang not found"
[ -n "$SDK" ] && [ -d "$SDK" ] || fail_phase sdk "iPhoneOS SDK not found"
[ -f "$SRC" ] || fail_phase source "missing $SRC"
SOURCE_SHA=$(shasum -a 256 "$SRC" | awk '{print $1}')

CODE_ONLY=$(python3 - "$SRC" <<'PY'
import re, sys
text = open(sys.argv[1], encoding="utf-8").read()
text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
text = re.sub(r"//[^\n]*", "", text)
sys.stdout.write(text)
PY
)
has() { printf '%s' "$CODE_ONLY" | grep -q -- "$1" && echo true || echo false; }
CHK_LOCKDOWN=$(has 'SBLockdownManager')
CHK_ACTIVATION=$(has '_setupActivationState')
CHK_ACT_CALLED=$(has '_setupActivationState CALLED')
CHK_ADDR_ACT=$(has '0x1c4bc8dfc')
CHK_SETUP=$(has 'SBSetupManager')
CHK_SETUP_SEL=$(has '_setSetupRequiredReason:')
CHK_SETUP_CALLED=$(has '_setSetupRequiredReason CALLED')
CHK_ADDR_SETUP=$(has '0x1c4cdd3a4')
CHK_UISCREEN=$(has 'UIScreen')
CHK_NIL_DEFENSE=$(has 'mainScreen nil')
CHK_TRY_CATCH=$(printf '%s' "$CODE_ONLY" | grep -q '@try' && printf '%s' "$CODE_ONLY" | grep -q '@catch' && echo true || echo false)
CHK_BOUNDS=$(has 'bounds=')
CHK_NATIVEBOUNDS=$(has 'nativeBounds')
CHK_SCALE=$(has 'scale=')
CHK_DEFERRED_SCREEN=$(printf '%s' "$CODE_ONLY" | grep -q 'log_screen("t+5s")' && printf '%s' "$CODE_ONLY" | grep -q 'log_screen("t+10s")' && echo true || echo false)
CHK_SNAPSHOT_SEL=$(has '_outputFormatForSnapshot:')
CHK_SNAPSHOT_CLS=$(has 'XBApplicationSnapshotManifestImpl')
CHK_ADDR_SNAPSHOT=$(has '0x1f1c91480')
CHK_VIBRANCY=$(has 'BSUIVibrancyEffectViewDisabled')
CHK_UNLOCK=$(printf '%s' "$CODE_ONLY" | grep -q 'unlock attempt=' && printf '%s' "$CODE_ONLY" | grep -q 'attempt < 120' && printf '%s' "$CODE_ONLY" | grep -q 'unlockUIFromSource:withOptions:' && echo true || echo false)
CHK_AUTOUNLOCK=$(has 'autounlock=0')
printf '%s' "$CODE_ONLY" | grep -Eq 'IOHID|BackBoardHID|inject_touch|SBSLockScreenService|SpringBoardServices' && CHK_NOHID=false || CHK_NOHID=true
printf '%s' "$CODE_ONLY" | grep -Ei 'CoreTelephony|AVCapture|AVFoundation|inject_media|telephony|battery|tweaks?' && CHK_NOMEDIA=false || CHK_NOMEDIA=true

# Constructor static check: hackios_sb_init must not touch UIScreen/mainScreen directly; every
# log_screen/unlock_state_log/unlock_attempt call there must be inside a dispatch_after block.
CTOR_CHECK=$(python3 - "$SRC" <<'PY'
import json, re, sys
text = open(sys.argv[1], encoding="utf-8").read()
text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
text = re.sub(r"//[^\n]*", "", text)
idx = text.find("hackios_sb_init(void)")
if idx < 0:
    print(json.dumps({"ok": False, "errors": ["hackios_sb_init not found"]}))
    sys.exit(1)
ctor = text[idx:]
errors = []
if "mainScreen" in ctor:
    errors.append("constructor mentions mainScreen")
if "UIScreen" in ctor:
    errors.append("constructor mentions UIScreen")
deferred = {"log_screen": 0, "unlock_state_log": 0, "unlock_attempt": 0}
for m in re.finditer(r"\b(log_screen|unlock_state_log|unlock_attempt)\s*\(", ctor):
    deferred[m.group(1)] += 1
    window = ctor[max(0, m.start() - 300):m.start()]
    if "dispatch_after(" not in window:
        errors.append(f"{m.group(1)} called in constructor outside dispatch_after")
if deferred["log_screen"] < 2:
    errors.append("constructor does not schedule the t+5s and t+10s log_screen blocks")
if deferred["unlock_state_log"] < 2:
    errors.append("constructor does not schedule the t+5s and t+10s unlock_state_log blocks")
if deferred["unlock_attempt"] < 1:
    errors.append("constructor does not schedule unlock_attempt")
print(json.dumps({"ok": not errors, "errors": errors, "ctor_has_uikit": "UIScreen" in ctor or "mainScreen" in ctor,
                  "deferred_calls": deferred, "ctor_length": len(ctor)}))
PY
)
CHK_CTOR=$(printf '%s' "$CTOR_CHECK" | python3 -c 'import json,sys; print("true" if json.load(sys.stdin).get("ok") else "false")' 2>/dev/null || echo false)
log "constructor check: $CTOR_CHECK"
log "source checks: lockdown=$CHK_LOCKDOWN activation=$CHK_ACTIVATION act_called=$CHK_ACT_CALLED addr_act=$CHK_ADDR_ACT setup=$CHK_SETUP setup_sel=$CHK_SETUP_SEL setup_called=$CHK_SETUP_CALLED addr_setup=$CHK_ADDR_SETUP"
log "source checks: uiscreen=$CHK_UISCREEN nil_defense=$CHK_NIL_DEFENSE try_catch=$CHK_TRY_CATCH bounds=$CHK_BOUNDS nativeBounds=$CHK_NATIVEBOUNDS scale=$CHK_SCALE deferred_screen=$CHK_DEFERRED_SCREEN"
log "source checks: snapshot_sel=$CHK_SNAPSHOT_SEL snapshot_cls=$CHK_SNAPSHOT_CLS addr_snapshot=$CHK_ADDR_SNAPSHOT vibrancy=$CHK_VIBRANCY unlock=$CHK_UNLOCK autounlock=$CHK_AUTOUNLOCK ctor=$CHK_CTOR nohid=$CHK_NOHID nomedia=$CHK_NOMEDIA"

log "compiling $SRC -> $OUT/out/libhackios-sb.dylib ($TARGET)"
# -x objective-c: UIKit.h and @try/@catch require Objective-C mode; the source is unchanged.
if ! "$CLANG" -x objective-c -arch arm64 -miphoneos-version-min=16.5 -isysroot "$SDK" -O2 -fblocks \
        -fobjc-exceptions -dynamiclib \
        -install_name "$INSTALL_NAME" \
        -framework Foundation -framework CoreFoundation -framework UIKit -framework CoreGraphics -lobjc \
        "$SRC" -o "$OUT/out/libhackios-sb.dylib" >> "$LOG" 2>&1; then
    fail_phase compile "clang failed (see logs/inject.log)"
fi
LIB="$OUT/out/libhackios-sb.dylib"
[ -f "$LIB" ] || fail_phase compile "libhackios-sb.dylib not produced"
[ "$(lipo -archs "$LIB")" = "arm64" ] || fail_phase compile "lipo reports $(lipo -archs "$LIB")"

log "signing $LIB (ad-hoc, 4 KiB pages, identifier $IDENTIFIER)"
if ! codesign --force --sign - --pagesize 4096 --identifier "$IDENTIFIER" --timestamp=none "$LIB" >> "$LOG" 2>&1; then
    fail_phase sign "codesign failed"
fi
codesign --verify --strict --verbose=2 "$LIB" >> "$LOG" 2>&1 || fail_phase verify "codesign --verify failed"
cp "$LIB" "$OUT/addons/libhackios-sb.dylib"

DETAIL=$(codesign -dvvv "$LIB" 2>&1)
LIB_CDHASH=$(printf '%s\n' "$DETAIL" | sed -n 's/^CDHash=//p' | head -1)
LIB_CDHASH_FULL=$(printf '%s\n' "$DETAIL" | sed -n 's/^CandidateCDHashFull sha256=//p' | head -1)
LIB_IDENT=$(printf '%s\n' "$DETAIL" | sed -n 's/^Identifier=//p' | head -1)
LIB_SHA=$(shasum -a 256 "$LIB" | awk '{print $1}')
LIB_BYTES=$(stat -f %z "$LIB")
LIB_MINOS=$(otool -l "$LIB" | awk '/LC_BUILD_VERSION/{f=1} f&&/^ +minos /{print $2; exit}')
LIB_SDK=$(otool -l "$LIB" | awk '/LC_BUILD_VERSION/{f=1} f&&/^ +sdk /{print $2; exit}')
LIB_ID=$(otool -D "$LIB" 2>/dev/null | sed -n '2p' | tr -d '[:space:]')
LIB_OTOOL_L=$(otool -L "$LIB")
LIB_OTOOL_HV=$(otool -hv "$LIB")
printf '%s\n' "$DETAIL" | tee "$OUT/codesign-dvvv.txt" >> "$OUT/build.log"
printf '%s\n' "$LIB_OTOOL_L" | tee -a "$OUT/build.log"
printf '%s\n' "$LIB_OTOOL_HV" | tee -a "$OUT/build.log"
file "$LIB" | tee -a "$OUT/build.log"

if [ "$LIB_MINOS" != "${IPHONEOS_DEPLOYMENT_TARGET:-16.5}" ] || [ -z "$LIB_CDHASH" ] || [ -z "$LIB_CDHASH_FULL" ]; then
    fail_phase verify "unexpected minos '$LIB_MINOS' or empty cdhash '$LIB_CDHASH'"
fi
if [ "$CHK_NOHID" != true ] || [ "$CHK_NOMEDIA" != true ]; then
    fail_phase verify "source still contains non-display hooks (nohid=$CHK_NOHID nomedia=$CHK_NOMEDIA)"
fi
if [ "$LIB_ID" != "$INSTALL_NAME" ]; then
    fail_phase verify "install_name '$LIB_ID' != '$INSTALL_NAME'"
fi
for check in CHK_LOCKDOWN CHK_ACTIVATION CHK_ACT_CALLED CHK_ADDR_ACT CHK_SETUP CHK_SETUP_SEL CHK_SETUP_CALLED \
             CHK_ADDR_SETUP CHK_UISCREEN CHK_NIL_DEFENSE CHK_TRY_CATCH CHK_BOUNDS CHK_NATIVEBOUNDS CHK_SCALE \
             CHK_DEFERRED_SCREEN CHK_SNAPSHOT_SEL CHK_SNAPSHOT_CLS CHK_ADDR_SNAPSHOT CHK_VIBRANCY CHK_UNLOCK \
             CHK_AUTOUNLOCK CHK_CTOR CHK_NOHID CHK_NOMEDIA; do
    if [ "${!check}" != true ]; then
        fail_phase verify "source check $check failed"
    fi
done
LIB_STATUS=built
export_vars
write_status built "" "libhackios-sb.dylib v3 built and signed for iOS ${IPHONEOS_DEPLOYMENT_TARGET:-16.5}"
log "PASS: libhackios-sb.dylib v3 cdhash=$LIB_CDHASH full=$LIB_CDHASH_FULL sha256=$LIB_SHA bytes=$LIB_BYTES minos=$LIB_MINOS id=$LIB_ID"
log "done"
