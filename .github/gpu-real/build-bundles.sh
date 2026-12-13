#!/bin/bash
# SPDX-License-Identifier: MIT
#
# Build the plugin bundles, linking the metal2vulkan bridge archive into the arm64 bundle
# when the bridge build produced one. A link failure is not fatal: the script falls back
# to the plain skeleton bundle and records why in build/gpu-real/bridge-link.json, so the
# artifact always has a usable bundle and an honest status.
set -uo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
OUT="$ROOT/build/gpu-real"
M2V="$OUT/libadreno_metal_bridge.a"
mkdir -p "$OUT"

record() {  # status detail
    STATUS_LINK="$1" DETAIL="$2" python3 - "$OUT/bridge-link.json" <<'PY'
import json, os, sys
json.dump({"status": os.environ["STATUS_LINK"], "detail": os.environ.get("DETAIL", ""),
           "archive": os.path.basename(os.environ.get("ARCHIVE") or "") or None},
          open(sys.argv[1], "w", encoding="utf-8"), indent=2)
open(sys.argv[1], "a").write("\n")
PY
}

if [ -f "$M2V" ]; then
    export ARCHIVE="$M2V"
    echo "[bundles] linking the bridge archive into the arm64 bundle"
    if ADDON_ARCH=arm64 ADDON_EXTRA_CFLAGS="-DNAM_M2V_STATIC" \
            ADDON_EXTRA_LDFLAGS="$M2V" \
            bash "$ROOT/.github/addon/build.sh" > "$OUT/bridge-link.log" 2>&1; then
        record linked "libadreno_metal_bridge.a linked into the arm64 bundle (strong nmb_selftest reference)"
        echo "[bundles] arm64 bundle linked with the metal2vulkan bridge"
    else
        tail -n 60 "$OUT/bridge-link.log" >> "$OUT/build.log"
        record failed "force_load link failed; falling back to the skeleton arm64 bundle"
        echo "[bundles] bridge link failed, rebuilding the skeleton arm64 bundle"
        if ! bash "$ROOT/.github/addon/build.sh" > "$OUT/build-arm64-skeleton.log" 2>&1; then
            echo "[bundles] skeleton arm64 bundle build failed" >&2
            exit 1
        fi
    fi
else
    record missing "bridge archive was not produced by the metal2vulkan attempt"
    if ! bash "$ROOT/.github/addon/build.sh" > "$OUT/build-arm64-skeleton.log" 2>&1; then
        echo "[bundles] arm64 bundle build failed" >&2
        exit 1
    fi
fi

if ! ADDON_ARCH=arm64e bash "$ROOT/.github/addon/build.sh" > "$OUT/build-arm64e.log" 2>&1; then
    echo "[bundles] arm64e bundle build failed" >&2
    exit 1
fi
echo "[bundles] bundles ready"
