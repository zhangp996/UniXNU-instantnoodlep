#!/bin/bash
# SPDX-License-Identifier: MIT
#
# Build and ad-hoc sign in2020-gputest, the on-device Metal discovery probe, plus its
# launchd daemon plist for the addon payload:
#   build/gputest/bin/in2020-gputest
#   build/gputest/daemons/in2020-gputest.plist
#   build/gputest/addon-manifest.json   (cdhash, cdhash_full, sha256, minos/sdk)
#
# The binary is arm64 and 4 KiB-page signed like the plugin, so the kernel side can add
# its CDHash to the owner trust cache the same way.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
SRC="$ROOT/.github/addon/gputest"
OUT="$ROOT/build/gputest"
BIN="$OUT/bin/in2020-gputest"
PLIST="$OUT/daemons/in2020-gputest.plist"
TARGET="${IPHONEOS_DEPLOYMENT_TARGET:-16.5}"

rm -rf "$OUT"
mkdir -p "$OUT/bin" "$OUT/daemons"

SDK=$(xcrun --sdk iphoneos --show-sdk-path)
SDK_VERSION=$(xcrun --sdk iphoneos --show-sdk-version)
XCODE_VERSION=$(xcodebuild -version | tr '\n' ' ' | sed 's/  */ /g')

echo "xcode:        $XCODE_VERSION"
echo "iphoneos sdk: $SDK_VERSION"
echo "compile:      arm64-apple-ios${TARGET}"

# The probe only needs Foundation and the public Metal headers: MTLCreateSystemDefaultDevice,
# device properties, a command queue and a compute pipeline from MSL source.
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

cp "$SRC/in2020-gputest.plist" "$PLIST"

# 4 KiB pages, ad-hoc, the same shape as the plugin bundle.
codesign --force --sign - --pagesize 4096 \
    --identifier org.blu-sharky.in2020-gputest \
    --timestamp=none "$BIN"
codesign --verify --strict --verbose=2 "$BIN" 2> "$OUT/codesign.txt"
codesign --display --verbose=4 "$BIN" 2>> "$OUT/codesign.txt"
cat "$OUT/codesign.txt"
CDHASH=$(sed -n 's/^CDHash=//p' "$OUT/codesign.txt" | sed -n '1p')
CDHASH_FULL=$(sed -n 's/^CandidateCDHashFull sha256=//p' "$OUT/codesign.txt" | sed -n '1p')

file "$BIN"
[ "$(lipo -archs "$BIN")" = "arm64" ]
otool -l "$BIN" > "$OUT/otool-l.txt"
grep -E 'LC_BUILD_VERSION|^ +platform |^ +minos |^ +sdk ' "$OUT/otool-l.txt" | sed -n '1,8p'
otool -L "$BIN" | sed -n '1,8p'
nm -u "$BIN" > "$OUT/nm-u.txt"
grep -q '_MTLCreateSystemDefaultDevice' "$OUT/nm-u.txt"
grep -q 'MTLCreateSystemDefaultDevice' "$OUT/nm-u.txt"

# The daemon plist is what launchd reads: fail here rather than at boot.
plutil -lint "$PLIST" > /dev/null
[ "$(plutil -extract Label raw "$PLIST")" = "org.blu-sharky.in2020-gputest" ]
[ "$(plutil -extract ProgramArguments.0 raw "$PLIST")" = "/private/var/ngpu/bin/in2020-gputest" ]
[ "$(plutil -extract RunAtLoad raw "$PLIST")" = "true" ]
[ "$(plutil -extract StandardOutPath raw "$PLIST")" = "/var/log/in2020-gputest.log" ]
[ "$(plutil -extract StandardErrorPath raw "$PLIST")" = "/var/log/in2020-gputest.log" ]
plutil -p "$PLIST"

BIN_SHA=$(shasum -a 256 "$BIN" | awk '{print $1}')
PLIST_SHA=$(shasum -a 256 "$PLIST" | awk '{print $1}')
{
    echo "executable      $BIN_SHA  bin/in2020-gputest"
    echo "daemon-plist    $PLIST_SHA  daemons/in2020-gputest.plist"
} | tee "$OUT/sha256.txt"

cat > "$OUT/addon-manifest.json" <<EOF
{
  "artifact": "in2020-gputest-ios16.5-arm64",
  "binary": "bin/in2020-gputest",
  "daemon_plist": "daemons/in2020-gputest.plist",
  "label": "org.blu-sharky.in2020-gputest",
  "program": "/private/var/ngpu/bin/in2020-gputest",
  "log": "/var/log/in2020-gputest.log",
  "output_prefix": "[in2020-gputest]",
  "architecture": "arm64",
  "ios_deployment_target": "${TARGET}",
  "iphoneos_sdk": "${SDK_VERSION}",
  "xcode": "${XCODE_VERSION}",
  "executable_sha256": "${BIN_SHA}",
  "daemon_plist_sha256": "${PLIST_SHA}",
  "cdhash": "${CDHASH:-unknown}",
  "cdhash_full": "${CDHASH_FULL:-unknown}",
  "git_commit": "${GITHUB_SHA:-unknown}",
  "github_run": "${GITHUB_RUN_ID:-local}"
}
EOF
cat "$OUT/addon-manifest.json"

echo "PASS: in2020-gputest and its daemon plist built, signed and packaged"
