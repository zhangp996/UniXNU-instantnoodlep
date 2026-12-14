#!/bin/bash
# SPDX-License-Identifier: MIT
#
# Build and ad-hoc sign in2020-unlock, the finite SpringBoardServices unlock request:
#   build/unlock/bin/in2020-unlock
#   build/unlock/daemons/org.blu-sharky.in2020-unlock.plist
#   build/unlock/addon-manifest.json   (cdhash, cdhash_full, sha256, minos/sdk)
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
SRC="$ROOT/.github/addon/gputest"
OUT="$ROOT/build/unlock"
BIN="$OUT/bin/in2020-unlock"
PLIST="$OUT/daemons/org.blu-sharky.in2020-unlock.plist"
TARGET="${IPHONEOS_DEPLOYMENT_TARGET:-16.5}"

rm -rf "$OUT"
mkdir -p "$OUT/bin" "$OUT/daemons"

SDK=$(xcrun --sdk iphoneos --show-sdk-path)
SDK_VERSION=$(xcrun --sdk iphoneos --show-sdk-version)
XCODE_VERSION=$(xcodebuild -version | tr '\n' ' ' | sed 's/  */ /g')

echo "xcode:        $XCODE_VERSION"
echo "iphoneos sdk: $SDK_VERSION"
echo "compile:      arm64-apple-ios${TARGET}"

xcrun --sdk iphoneos clang++ \
    -target "arm64-apple-ios${TARGET}" \
    -isysroot "$SDK" \
    -std=c++17 \
    -fblocks \
    -O2 -g \
    -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-declarations \
    -o "$BIN" \
    -lobjc \
    -framework Foundation \
    -Wl,-headerpad_max_install_names \
    "$SRC/in2020-unlock.mm"

cp "$SRC/daemons/org.blu-sharky.in2020-unlock.plist" "$PLIST"
plutil -lint "$PLIST" > /dev/null
[ "$(plutil -extract Label raw "$PLIST")" = "org.blu-sharky.in2020-unlock" ]
[ "$(plutil -extract ProgramArguments.0 raw "$PLIST")" = "/private/var/ngpu/bin/in2020-unlock" ]
[ "$(plutil -extract RunAtLoad raw "$PLIST")" = "true" ]
[ "$(plutil -extract ThrottleInterval raw "$PLIST")" = "30" ]
[ "$(plutil -extract StandardErrorPath raw "$PLIST")" = "/dev/null" ]
plutil -p "$PLIST"

codesign --force --sign - --pagesize 4096 \
    --identifier org.blu-sharky.in2020-unlock \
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
grep -q 'objc_msgSend' "$OUT/nm-u.txt"
grep -q 'dispatch_after' "$OUT/nm-u.txt"

BIN_SHA=$(shasum -a 256 "$BIN" | awk '{print $1}')
PLIST_SHA=$(shasum -a 256 "$PLIST" | awk '{print $1}')
{
    echo "executable      $BIN_SHA  bin/in2020-unlock"
    echo "daemon-plist    $PLIST_SHA  daemons/org.blu-sharky.in2020-unlock.plist"
} | tee "$OUT/sha256.txt"

cat > "$OUT/addon-manifest.json" <<EOF
{
  "artifact": "in2020-unlock-ios16.5-arm64",
  "binary": "bin/in2020-unlock",
  "daemon_plist": "daemons/org.blu-sharky.in2020-unlock.plist",
  "label": "org.blu-sharky.in2020-unlock",
  "program": "/private/var/ngpu/bin/in2020-unlock",
  "output_prefix": "[in2020-unlock]",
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

echo "PASS: in2020-unlock and its daemon plist built, signed and packaged"
