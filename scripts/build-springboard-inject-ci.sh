#!/bin/bash
# SPDX-License-Identifier: MIT
#
# ufs290: re-sign the injected SpringBoard copy (LC_LOAD_DYLIB
# /System/Library/Extensions/libhackios-sb.dylib) for iOS 16.5, following the kernel
# worker's build-springboard-inject-ci.sh:
#   1. verify SpringBoard.bin / SpringBoard.injected (hashes, headers, LC_LOAD_DYLIB,
#      sections unchanged)
#   2. extract the original entitlements with codesign -d --entitlements :-
#   3. copy injected -> springboard/SpringBoard, codesign --remove-signature, then
#      codesign --force --sign - --pagesize 4096 --identifier com.apple.SpringBoard
#      --timestamp=none --entitlements <orig>; if that is refused/fails verification,
#      record the error and fall back to signing without entitlements
#   4. verify strict, check otool -L has libhackios-sb.dylib and otool -hv is
#      ncmds 22 / sizeofcmds 1408, read back the embedded entitlements and compare
#      with the extracted ones, record cdhash(full)/sha256/bytes
#
#   build/springboard/springboard/SpringBoard
#   build/springboard/{sign.json, inputs.json, SpringBoard.entitlements.plist,
#                      otool-L.txt, otool-hv.txt, springboard.codesign.txt, logs/}
#
# Tolerant: a failure writes sign.json status/step/detail and exits 0 so the artifact
# carries the evidence; no fake signature or hash.
set -uo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
OUT=${3:-"$ROOT/build/springboard"}
ORIG=${1:-"$ROOT/.github/assets/springboard/SpringBoard.bin"}
INJECTED=${2:-"$ROOT/.github/assets/springboard/SpringBoard.injected"}
LOGS="$OUT/logs"
TARGET="$OUT/springboard/SpringBoard"
IDENTIFIER="${SPRINGBOARD_IDENTIFIER:-com.apple.SpringBoard}"
EXPECT_DYLIB="/System/Library/Extensions/libhackios-sb.dylib"
LOG="$LOGS/inject.log"
mkdir -p "$OUT/springboard" "$LOGS"
: > "$LOG"

log() { echo "[springboard] $*" | tee -a "$LOG"; }

write_status() {  # status step detail
    STATUS="$1" STEP_NAME="$2" DETAIL="$3" python3 - "$OUT/sign.json" <<'PY'
import json, os, sys
data = {
    "status": os.environ["STATUS"],
    "step": os.environ.get("STEP_NAME", ""),
    "detail": os.environ.get("DETAIL", ""),
    "inputs_file": "inputs.json",
    "original": {
        "asset": ".github/assets/springboard/SpringBoard.bin",
        "sha256": os.environ.get("ORIG_SHA", ""),
        "bytes": os.environ.get("ORIG_BYTES", ""),
    },
    "injected": {
        "asset": ".github/assets/springboard/SpringBoard.injected",
        "sha256": os.environ.get("INJ_SHA", ""),
        "bytes": os.environ.get("INJ_BYTES", ""),
    },
    "signing": {
        "status": os.environ.get("SIGN_STATUS", "failed"),
        "detail": os.environ.get("SIGN_DETAIL", ""),
        "identifier": os.environ.get("IDENTIFIER", ""),
        "ad_hoc": os.environ.get("SIGN_ADHOC", "false") == "true",
        "pagesize": 4096,
        "entitlements_extracted": os.environ.get("ENT_EXTRACTED", "false") == "true",
        "entitlements_keys": os.environ.get("ENT_KEYS", ""),
        "entitlements_sha256": os.environ.get("ENT_SHA", ""),
        "entitlements_bytes": os.environ.get("ENT_BYTES", ""),
        "entitlements_mode": os.environ.get("ENT_MODE", "none"),
        "entitlements_embedded": os.environ.get("ENT_EMBEDDED", "false") == "true",
        "entitlements_roundtrip_equal": (None if os.environ.get("ENT_ROUNDTRIP", "") == ""
                                         else os.environ.get("ENT_ROUNDTRIP") == "true"),
        "entitlements_attempt_error": os.environ.get("ENT_ATTEMPT_ERROR", ""),
        "fallback_without_entitlements": os.environ.get("ENT_FALLBACK", "false") == "true",
        "fallback_error": os.environ.get("ENT_FALLBACK_ERROR", ""),
    },
    "springboard": {
        "status": os.environ.get("SB_STATUS", "missing"),
        "file": "springboard/SpringBoard" if os.environ.get("SB_STATUS") == "built" else "",
        "cdhash": os.environ.get("SB_CDHASH", ""),
        "cdhash_full": os.environ.get("SB_CDHASH_FULL", ""),
        "sha256": os.environ.get("SB_SHA", ""),
        "bytes": os.environ.get("SB_BYTES", ""),
        "ncmds": os.environ.get("SB_NCMDS", ""),
        "sizeofcmds": os.environ.get("SB_SIZEOFCMDS", ""),
        "identifier": os.environ.get("SB_IDENTIFIER", ""),
        "signature": os.environ.get("SB_SIGNATURE", ""),
        "minos": os.environ.get("SB_MINOS", ""),
        "sdk": os.environ.get("SB_SDK", ""),
        "otool_l": os.environ.get("SB_OTOOL_L", "").splitlines(),
        "otool_hv": os.environ.get("SB_OTOOL_HV", "").splitlines(),
    },
    "log": "logs/inject.log",
}
json.dump(data, open(sys.argv[1], "w", encoding="utf-8"), indent=2)
open(sys.argv[1], "a").write("\n")
PY
}

export_vars() {
    export ORIG_SHA ORIG_BYTES INJ_SHA INJ_BYTES
    export SIGN_STATUS SIGN_DETAIL IDENTIFIER SIGN_ADHOC
    export ENT_EXTRACTED ENT_KEYS ENT_SHA ENT_BYTES ENT_MODE ENT_EMBEDDED ENT_ROUNDTRIP
    export ENT_ATTEMPT_ERROR ENT_FALLBACK ENT_FALLBACK_ERROR
    export SB_STATUS SB_CDHASH SB_CDHASH_FULL SB_SHA SB_BYTES SB_NCMDS SB_SIZEOFCMDS
    export SB_IDENTIFIER SB_SIGNATURE SB_MINOS SB_SDK SB_OTOOL_L SB_OTOOL_HV
}

fail_phase() {  # step detail
    export_vars
    log "FAILED at $1: $2"
    tail -n 80 "$LOG" >> "$OUT/build.log" 2>/dev/null || true
    write_status failed "$1" "$2"
    exit 0
}

ORIG_SHA=""; ORIG_BYTES=""; INJ_SHA=""; INJ_BYTES=""
SIGN_STATUS=failed; SIGN_DETAIL=""; SIGN_ADHOC=false
ENT_EXTRACTED=false; ENT_KEYS=""; ENT_SHA=""; ENT_BYTES=""; ENT_MODE="none"; ENT_EMBEDDED=false; ENT_ROUNDTRIP=""
ENT_ROUNDTRIP_JSON=""
ENT_ATTEMPT_ERROR=""; ENT_FALLBACK=false; ENT_FALLBACK_ERROR=""
SB_STATUS=missing; SB_CDHASH=""; SB_CDHASH_FULL=""; SB_SHA=""; SB_BYTES=""; SB_NCMDS=""; SB_SIZEOFCMDS=""
SB_IDENTIFIER=""; SB_SIGNATURE=""; SB_MINOS=""; SB_SDK=""; SB_OTOOL_L=""; SB_OTOOL_HV=""

[ -f "$ORIG" ] || fail_phase inputs "missing $ORIG"
[ -f "$INJECTED" ] || fail_phase inputs "missing $INJECTED"
ORIG_SHA=$(shasum -a 256 "$ORIG" | awk '{print $1}')
ORIG_BYTES=$(stat -f %z "$ORIG")
INJ_SHA=$(shasum -a 256 "$INJECTED" | awk '{print $1}')
INJ_BYTES=$(stat -f %z "$INJECTED")

log "verifying inputs (original $ORIG_SHA, injected $INJ_SHA)"
if ! python3 "$ROOT/.github/springboard-inject/inspect_springboard.py" "$ORIG" "$INJECTED" \
        --out "$OUT/inputs.json" >> "$LOG" 2>&1; then
    fail_phase inputs "SpringBoard input verification failed (see logs/inject.log)"
fi

# Extract the original entitlements.
log "extracting entitlements from the original SpringBoard"
codesign -d --entitlements :- "$ORIG" > "$OUT/SpringBoard.entitlements.raw.xml" 2> "$OUT/entitlements.log" || true
ENT_JSON=$(python3 - "$OUT/SpringBoard.entitlements.raw.xml" "$OUT/SpringBoard.entitlements.plist" <<'PY'
import hashlib, json, plistlib, sys
raw = open(sys.argv[1], "rb").read()
out_path = sys.argv[2]
data = None
for cand in (raw, raw[raw.find(b"<?xml"):] if b"<?xml" in raw else b"",
             raw[raw.find(b"<plist"):] if b"<plist" in raw else b""):
    if not cand:
        continue
    try:
        parsed = plistlib.loads(cand)
    except Exception:
        continue
    if isinstance(parsed, dict) and parsed:
        data = parsed
        break
if data:
    blob = plistlib.dumps(data)
    open(out_path, "wb").write(blob)
    print(json.dumps({"extracted": True, "keys": len(data), "bytes": len(blob),
                      "sha256": hashlib.sha256(blob).hexdigest(),
                      "key_names": sorted(data.keys())}))
else:
    print(json.dumps({"extracted": False, "error": "codesign -d --entitlements produced no plist"}))
PY
)
log "entitlements: $ENT_JSON"
ENT_EXTRACTED=$(printf '%s' "$ENT_JSON" | python3 -c 'import json,sys; print("true" if json.load(sys.stdin).get("extracted") else "false")')
if [ "$ENT_EXTRACTED" = true ]; then
    ENT_KEYS=$(printf '%s' "$ENT_JSON" | python3 -c 'import json,sys; print(json.load(sys.stdin).get("keys",""))')
    ENT_BYTES=$(printf '%s' "$ENT_JSON" | python3 -c 'import json,sys; print(json.load(sys.stdin).get("bytes",""))')
    ENT_SHA=$(printf '%s' "$ENT_JSON" | python3 -c 'import json,sys; print(json.load(sys.stdin).get("sha256",""))')
fi

attempt_sign() {  # use_entitlements(yes/no) mode
    local use_ent="$1" mode="$2" rc
    cp "$INJECTED" "$TARGET"
    codesign --remove-signature "$TARGET" >> "$LOG" 2>&1 || true
    if [ "$use_ent" = yes ]; then
        codesign --force --sign - --pagesize 4096 --identifier "$IDENTIFIER" --timestamp=none \
            --entitlements "$OUT/SpringBoard.entitlements.plist" "$TARGET" >> "$LOG" 2>&1
    else
        codesign --force --sign - --pagesize 4096 --identifier "$IDENTIFIER" --timestamp=none \
            "$TARGET" >> "$LOG" 2>&1
    fi
    rc=$?
    if [ $rc -ne 0 ]; then
        log "codesign ($mode) exited $rc"
        return 1
    fi
    if ! codesign --verify --strict --verbose=2 "$TARGET" >> "$LOG" 2>&1; then
        log "codesign --verify ($mode) failed"
        return 1
    fi
    ENT_MODE="$mode"
    return 0
}

SIGNED=0
if [ "$ENT_EXTRACTED" = true ]; then
    log "signing with the original entitlements ($ENT_KEYS keys)"
    if attempt_sign yes embedded; then
        SIGNED=1
    else
        ENT_ATTEMPT_ERROR=$(tail -n 8 "$LOG" | tr '\n' '|')
        ENT_FALLBACK=true
    fi
fi
if [ "$SIGNED" -eq 0 ]; then
    if [ "$ENT_EXTRACTED" = true ]; then
        log "fallback: signing without entitlements"
        if attempt_sign no none-fallback; then
            SIGNED=1
        else
            ENT_FALLBACK_ERROR=$(tail -n 8 "$LOG" | tr '\n' '|')
        fi
    else
        log "no entitlements extracted; signing without entitlements"
        if attempt_sign no none-no-extract; then
            SIGNED=1
        fi
    fi
fi
[ "$SIGNED" -eq 1 ] || fail_phase sign "codesign failed (entitlements extracted=$ENT_EXTRACTED)"

# Verify structure and read back facts.
DETAIL=$(codesign -dvvv "$TARGET" 2>&1)
printf '%s\n' "$DETAIL" > "$OUT/springboard.codesign.txt"
SB_CDHASH=$(printf '%s\n' "$DETAIL" | sed -n 's/^CDHash=//p' | head -1)
SB_CDHASH_FULL=$(printf '%s\n' "$DETAIL" | sed -n 's/^CandidateCDHashFull sha256=//p' | head -1)
SB_IDENTIFIER=$(printf '%s\n' "$DETAIL" | sed -n 's/^Identifier=//p' | head -1)
SB_SIGNATURE=$(printf '%s\n' "$DETAIL" | sed -n 's/^Signature=//p' | head -1)
printf '%s\n' "$DETAIL" | grep -q 'Signature=adhoc' && SIGN_ADHOC=true
SB_SHA=$(shasum -a 256 "$TARGET" | awk '{print $1}')
SB_BYTES=$(stat -f %z "$TARGET")
SB_OTOOL_L=$(otool -L "$TARGET")
SB_OTOOL_HV=$(otool -hv "$TARGET")
SB_MINOS=$(otool -l "$TARGET" | awk '/LC_BUILD_VERSION/{f=1} f&&/^ +minos /{print $2; exit}')
SB_SDK=$(otool -l "$TARGET" | awk '/LC_BUILD_VERSION/{f=1} f&&/^ +sdk /{print $2; exit}')
printf '%s\n' "$SB_OTOOL_L" > "$OUT/otool-L.txt"
printf '%s\n' "$SB_OTOOL_HV" > "$OUT/otool-hv.txt"
printf '%s\n' "$SB_OTOOL_L" | tee -a "$LOG"
printf '%s\n' "$SB_OTOOL_HV" | tee -a "$LOG"

printf '%s\n' "$SB_OTOOL_L" | grep -Fq "$EXPECT_DYLIB" ||
    fail_phase verify "otool -L does not list $EXPECT_DYLIB"
python3 - "$OUT/otool-hv.txt" <<'PY' || fail_phase verify "otool -hv is not ncmds 22 / sizeofcmds 1408"
import re, sys
text = open(sys.argv[1]).read()
m = re.search(r"MH_MAGIC_64\s+\S+\s+\S+\s+\S+\s+\S+\s+(\d+)\s+(\d+)", text)
assert m and int(m.group(1)) == 22 and int(m.group(2)) == 1408, text
print("otool -hv: ncmds=22 sizeofcmds=1408")
PY
SB_NCMDS=22
SB_SIZEOFCMDS=1408
[ -n "$SB_CDHASH" ] && [ -n "$SB_CDHASH_FULL" ] || fail_phase verify "codesign printed no CDHash"

# Read back embedded entitlements and compare with the extracted ones.
if [ "$ENT_MODE" = embedded ]; then
    codesign -d --entitlements :- "$TARGET" > "$OUT/SpringBoard.entitlements.roundtrip.xml" 2>> "$LOG" || true
    ENT_ROUNDTRIP_JSON=$(python3 - "$OUT/SpringBoard.entitlements.plist" "$OUT/SpringBoard.entitlements.roundtrip.xml" <<'PY'
import json, plistlib, sys
orig = plistlib.load(open(sys.argv[1], "rb"))
raw = open(sys.argv[2], "rb").read()
emb = None
for cand in (raw, raw[raw.find(b"<?xml"):] if b"<?xml" in raw else b"",
             raw[raw.find(b"<plist"):] if b"<plist" in raw else b""):
    if not cand:
        continue
    try:
        parsed = plistlib.loads(cand)
    except Exception:
        continue
    if isinstance(parsed, dict):
        emb = parsed
        break
equal = emb == orig
print(json.dumps({"embedded": bool(emb), "equal": equal, "keys": len(emb or {})}))
sys.exit(0 if equal else 1)
PY
    ) && ENT_EMBEDDED=true || ENT_EMBEDDED=false
    log "entitlements roundtrip: $ENT_ROUNDTRIP_JSON"
    ENT_ROUNDTRIP=$(printf '%s' "$ENT_ROUNDTRIP_JSON" | python3 -c 'import json, sys; print("true" if json.load(sys.stdin).get("equal") else "false")' 2>/dev/null || echo false)
fi

printf '%s\n' "$SB_CDHASH_FULL" > "$OUT/cdhash_full.txt"
{
    echo "# entry  cdhash(20B, AMFI)  cdhash_full(32B sha256)  sha256  file"
    echo "SpringBoard  $SB_CDHASH  $SB_CDHASH_FULL  $SB_SHA  springboard/SpringBoard"
} > "$OUT/cdhashes.txt"
echo "$SB_SHA  springboard/SpringBoard" > "$OUT/SHA256SUMS"

SB_STATUS=built
SIGN_STATUS=signed
SIGN_DETAIL="re-signed ad-hoc SpringBoard with $ENT_MODE entitlements"
export_vars
write_status signed "" "$SIGN_DETAIL"
log "PASS: SpringBoard cdhash=$SB_CDHASH full=$SB_CDHASH_FULL sha256=$SB_SHA bytes=$SB_BYTES mode=$ENT_MODE ent_keys=$ENT_KEYS roundtrip=$ENT_EMBEDDED"
log "done"
