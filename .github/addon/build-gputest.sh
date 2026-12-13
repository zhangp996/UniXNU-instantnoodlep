#!/bin/bash
# SPDX-License-Identifier: MIT
#
# Build and ad-hoc sign in2020-gputest, the on-device Metal discovery probe, with the
# entitlements and launchd jobs the addon payload needs:
#   build/gputest/bin/in2020-gputest
#   build/gputest/daemons/org.blu-sharky.in2020-gputest.plist
#   build/gputest/daemons/com.apple.iomfb_fdr_loader.plist
#   build/gputest/daemons/com.apple.bluetoothd.plist
#   build/gputest/addon-manifest.json   (cdhash, cdhash_full, sha256, entitlements)
#
# Entitlements (from the official build-adreno-metal-plugin.py): no-container, the IOKit
# user client classes the daemon opens (AGXDeviceUserClient and our IOAcceleratorES), and
# the logging entitlements. The binary is 4 KiB-page signed, so its CDHash can join the
# owner trust cache like the plugin's.
#
# launchd may enumerate /System/Library/LaunchDaemons without our overlay's new names, so
# the same job is also offered under the names of existing, non-essential RunAtLoad jobs
# (com.apple.iomfb_fdr_loader, com.apple.bluetoothd) - the reason is quoted from the
# reference script.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
SRC="$ROOT/.github/addon/gputest"
OUT="$ROOT/build/gputest"
BIN="$OUT/bin/in2020-gputest"
ENTITLEMENTS="$SRC/in2020-gputest.entitlements"
TARGET="${IPHONEOS_DEPLOYMENT_TARGET:-16.5}"
PROGRAM="/private/var/ngpu/bin/in2020-gputest"
PLISTS=(
    org.blu-sharky.in2020-gputest.plist
    com.apple.iomfb_fdr_loader.plist
    com.apple.bluetoothd.plist
)

rm -rf "$OUT"
mkdir -p "$OUT/bin" "$OUT/daemons"

SDK=$(xcrun --sdk iphoneos --show-sdk-path)
SDK_VERSION=$(xcrun --sdk iphoneos --show-sdk-version)
XCODE_VERSION=$(xcodebuild -version | tr '\n' ' ' | sed 's/  */ /g')

echo "xcode:        $XCODE_VERSION"
echo "iphoneos sdk: $SDK_VERSION"
echo "compile:      arm64-apple-ios${TARGET}"

# The probe needs Foundation and the public Metal headers only.
xcrun --sdk iphoneos clang++ \
    -target "arm64-apple-ios${TARGET}" \
    -isysroot "$SDK" \
    -std=c++17 \
    -fobjc-arc \
    -O2 -g \
    -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-declarations \
    -o "$BIN" \
    -framework Foundation \
    -framework Metal \
    -Wl,-headerpad_max_install_names \
    "$SRC/in2020-gputest.mm"

plutil -lint "$ENTITLEMENTS" > /dev/null

# 4 KiB pages, ad-hoc, with the daemon entitlements.
codesign --force --sign - --pagesize 4096 \
    --identifier org.blu-sharky.in2020-gputest \
    --entitlements "$ENTITLEMENTS" \
    --timestamp=none "$BIN"
codesign --verify --strict --verbose=2 "$BIN" 2> "$OUT/codesign.txt"
codesign --display --verbose=4 "$BIN" 2>> "$OUT/codesign.txt"
cat "$OUT/codesign.txt"
CDHASH=$(sed -n 's/^CDHash=//p' "$OUT/codesign.txt" | sed -n '1p')
CDHASH_FULL=$(sed -n 's/^CandidateCDHashFull sha256=//p' "$OUT/codesign.txt" | sed -n '1p')
ENT_SHA=$(shasum -a 256 "$ENTITLEMENTS" | awk '{print $1}')

# The entitlements must survive the signature byte for byte; a mismatch is a hard fail.
codesign -d --entitlements :- "$BIN" > "$OUT/entitlements-signed.plist" 2> /dev/null
python3 - "$ENTITLEMENTS" "$OUT/entitlements-signed.plist" <<'PY'
import plistlib
import sys

source = plistlib.load(open(sys.argv[1], "rb"))
signed = plistlib.load(open(sys.argv[2], "rb"))
if source != signed:
    print("entitlements mismatch:\nsource=%r\nsigned=%r" % (source, signed))
    sys.exit(1)
classes = source.get("com.apple.security.iokit-user-client-class", [])
for required in ("AGXDeviceUserClient", "IOAcceleratorES"):
    if required not in classes:
        print("missing iokit user client class: %s" % required)
        sys.exit(1)
print("entitlements verified on the binary: %s" % ", ".join(sorted(source)))
PY

file "$BIN"
[ "$(lipo -archs "$BIN")" = "arm64" ]
otool -l "$BIN" > "$OUT/otool-l.txt"
grep -E 'LC_BUILD_VERSION|^ +platform |^ +minos |^ +sdk ' "$OUT/otool-l.txt" | sed -n '1,8p'
otool -L "$BIN" | sed -n '1,8p'
nm -u "$BIN" > "$OUT/nm-u.txt"
grep -q 'MTLCreateSystemDefaultDevice' "$OUT/nm-u.txt"

# The launchd jobs: the probe's own name plus the two existing non-essential jobs that
# launchd is certain to enumerate (see the header comment). Every job runs the same binary.
for plist in "${PLISTS[@]}"; do
    cp "$SRC/daemons/$plist" "$OUT/daemons/$plist"
    plutil -lint "$OUT/daemons/$plist" > /dev/null
    [ "$(plutil -extract ProgramArguments.0 raw "$OUT/daemons/$plist")" = "$PROGRAM" ]
    [ "$(plutil -extract RunAtLoad raw "$OUT/daemons/$plist")" = "true" ]
    [ "$(plutil -extract KeepAlive raw "$OUT/daemons/$plist")" = "false" ]
    [ "$(plutil -extract StandardErrorPath raw "$OUT/daemons/$plist")" = "/dev/null" ]
done
[ "$(plutil -extract Label raw "$OUT/daemons/org.blu-sharky.in2020-gputest.plist")" = "org.blu-sharky.in2020-gputest" ]
[ "$(plutil -extract ThrottleInterval raw "$OUT/daemons/org.blu-sharky.in2020-gputest.plist")" = "30" ]
[ "$(plutil -extract UserName raw "$OUT/daemons/org.blu-sharky.in2020-gputest.plist")" = "root" ]
[ "$(plutil -extract Label raw "$OUT/daemons/com.apple.iomfb_fdr_loader.plist")" = "com.apple.iomfb_fdr_loader" ]
[ "$(plutil -extract LimitLoadToSessionType raw "$OUT/daemons/com.apple.iomfb_fdr_loader.plist")" = "System" ]
[ "$(plutil -extract ProcessType raw "$OUT/daemons/com.apple.iomfb_fdr_loader.plist")" = "Interactive" ]
[ "$(plutil -extract Label raw "$OUT/daemons/com.apple.bluetoothd.plist")" = "com.apple.bluetoothd" ]
[ "$(plutil -extract ProcessType raw "$OUT/daemons/com.apple.bluetoothd.plist")" = "Interactive" ]
for plist in "${PLISTS[@]}"; do
    plutil -p "$OUT/daemons/$plist"
done

BIN_SHA=$(shasum -a 256 "$BIN" | awk '{print $1}')
{
    echo "executable      $BIN_SHA  bin/in2020-gputest"
    for plist in "${PLISTS[@]}"; do
        echo "daemon-plist    $(shasum -a 256 "$OUT/daemons/$plist" | awk '{print $1}')  daemons/$plist"
    done
} | tee "$OUT/sha256.txt"

cat > "$OUT/addon-manifest.json" <<EOF
{
  "artifact": "in2020-gputest-ios16.5-arm64",
  "binary": "bin/in2020-gputest",
  "program": "${PROGRAM}",
  "log": "/dev/console",
  "output_prefix": "[in2020-gputest]",
  "architecture": "arm64",
  "ios_deployment_target": "${TARGET}",
  "iphoneos_sdk": "${SDK_VERSION}",
  "xcode": "${XCODE_VERSION}",
  "entitlements": {
    "file": "in2020-gputest.entitlements",
    "sha256": "${ENT_SHA}",
    "validated_on_binary": true,
    "keys": [
      "com.apple.private.security.no-container",
      "com.apple.security.iokit-user-client-class",
      "com.apple.private.logging.admin",
      "com.apple.private.logging.diagnostic",
      "com.apple.private.logging.stream"
    ],
    "iokit_user_client_class": ["AGXDeviceUserClient", "IOAcceleratorES"]
  },
  "daemon_plists": [
    {"name": "org.blu-sharky.in2020-gputest.plist", "label": "org.blu-sharky.in2020-gputest", "sha256": "$(shasum -a 256 "$OUT/daemons/org.blu-sharky.in2020-gputest.plist" | awk '{print $1}')"},
    {"name": "com.apple.iomfb_fdr_loader.plist", "label": "com.apple.iomfb_fdr_loader", "sha256": "$(shasum -a 256 "$OUT/daemons/com.apple.iomfb_fdr_loader.plist" | awk '{print $1}')"},
    {"name": "com.apple.bluetoothd.plist", "label": "com.apple.bluetoothd", "sha256": "$(shasum -a 256 "$OUT/daemons/com.apple.bluetoothd.plist" | awk '{print $1}')"}
  ],
  "executable_sha256": "${BIN_SHA}",
  "cdhash": "${CDHASH:-unknown}",
  "cdhash_full": "${CDHASH_FULL:-unknown}",
  "git_commit": "${GITHUB_SHA:-unknown}",
  "github_run": "${GITHUB_RUN_ID:-local}"
}
EOF
cat "$OUT/addon-manifest.json"

echo "PASS: in2020-gputest signed with entitlements; three launchd jobs packaged"
