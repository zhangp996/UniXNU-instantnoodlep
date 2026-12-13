#!/bin/bash
# SPDX-License-Identifier: MIT
#
# Build and ad-hoc sign the NativeAdrenoMetal.bundle for iOS 16.5 on a macOS runner:
# .github/addon/NativeAdrenoMetal.mm (+ NativeAdrenoMetalABI.h, Info.plist).
#
# Environment:
#   IPHONEOS_DEPLOYMENT_TARGET  default 16.5 (LC_BUILD_VERSION minos)
#   ADDON_ARCH                  default arm64; arm64e is the render server's own slice
#                               on arm64e devices (the workflow builds both)
#
# Output below build/$ADDON_ARCH: NativeAdrenoMetal.bundle, *.tar.gz,
# addon-manifest.json, sha256.txt, bundle-tree.txt, codesign.txt, nm.txt, otool-l.txt,
# and a copy of NativeAdrenoMetalABI.h (the kernel-side contract).
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
SRC="$ROOT/.github/addon"
ARCH="${ADDON_ARCH:-arm64}"
OUT="$ROOT/build/$ARCH"
BUNDLE="$OUT/NativeAdrenoMetal.bundle"
EXE="$BUNDLE/NativeAdrenoMetal"
TARGET="${IPHONEOS_DEPLOYMENT_TARGET:-16.5}"
ARCHIVE="$OUT/NativeAdrenoMetal-ios${TARGET}-${ARCH}.tar.gz"

rm -rf "$OUT"
mkdir -p "$BUNDLE"

SDK=$(xcrun --sdk iphoneos --show-sdk-path)
SDK_VERSION=$(xcrun --sdk iphoneos --show-sdk-version)
XCODE_VERSION=$(xcodebuild -version | tr '\n' ' ' | sed 's/  */ /g')

echo "xcode:        $XCODE_VERSION"
echo "iphoneos sdk: $SDK_VERSION"
echo "sdk path:     $SDK"
echo "compile:      ${ARCH}-apple-ios${TARGET}"

# The bundle executable. Foundation and Metal come from the runner's iPhoneOS SDK; Metal
# is linked because the real device implements MTLDevice, the skeleton only declares it.
# IOKit is private on iOS and resolved with dlopen/dlsym inside the plugin.
xcrun --sdk iphoneos clang++ \
    -target "${ARCH}-apple-ios${TARGET}" \
    -isysroot "$SDK" \
    -std=c++17 \
    -fobjc-arc \
    -O2 -g \
    -Wall -Wextra -Wno-unused-parameter \
    -bundle \
    -o "$EXE" \
    -framework Foundation \
    -framework Metal \
    -Wl,-headerpad_max_install_names \
    ${ADDON_EXTRA_CFLAGS:-} \
    "$SRC/NativeAdrenoMetal.mm" \
    ${ADDON_EXTRA_LDFLAGS:-}

# clang writes the dSYM inside the bundle when the output path is in it; move it beside
# the bundle so the bundle carries only the executable, Info.plist and the signature seal.
if [ -d "$BUNDLE/NativeAdrenoMetal.dSYM" ]; then
    mv "$BUNDLE/NativeAdrenoMetal.dSYM" "$OUT/NativeAdrenoMetal.dSYM"
fi

cp "$SRC/Info.plist" "$BUNDLE/Info.plist"
cp "$SRC/NativeAdrenoMetalABI.h" "$OUT/NativeAdrenoMetalABI.h"
plutil -lint "$BUNDLE/Info.plist" > /dev/null

# The keys the original discovery reads, checked against the class the build exports.
[ "$(plutil -extract MetalPluginName raw "$BUNDLE/Info.plist")" = "NativeAdrenoMetal" ]
[ "$(plutil -extract MetalPluginClassName raw "$BUNDLE/Info.plist")" = "NativeAdrenoMetalDevice" ]
[ "$(plutil -extract NSPrincipalClass raw "$BUNDLE/Info.plist")" = "NativeAdrenoMetalDevice" ]

# Ad-hoc signature with 4 KiB pages, the page size iOS 16.5 loads.
codesign --force --sign - --pagesize 4096 \
    --identifier org.blu-sharky.NativeAdrenoMetal \
    --timestamp=none "$BUNDLE"
codesign --verify --strict --verbose=2 "$BUNDLE" 2> "$OUT/codesign.txt"
codesign --display --verbose=4 "$BUNDLE" 2>> "$OUT/codesign.txt"
cat "$OUT/codesign.txt"
CDHASH=$(sed -n 's/^CDHash=//p' "$OUT/codesign.txt" | sed -n '1p')

# Only the executable, Info.plist and the signature seal belong in the bundle.
ls -A "$BUNDLE" | sort
[ "$(ls -A "$BUNDLE" | wc -l | tr -d ' ')" = "3" ]

file "$EXE"
[ "$(lipo -archs "$EXE")" = "$ARCH" ]
otool -l "$EXE" > "$OUT/otool-l.txt"
grep -E 'LC_BUILD_VERSION|^ +platform |^ +minos |^ +sdk ' "$OUT/otool-l.txt" | sed -n '1,8p'
nm -gU "$EXE" > "$OUT/nm.txt"
grep -q 'NativeAdrenoMetalPluginKind' "$OUT/nm.txt"
grep -q '_OBJC_CLASS_$_NativeAdrenoMetalDevice' "$OUT/nm.txt"
grep 'NativeAdrenoMetal' "$OUT/nm.txt" | sort

(cd "$OUT" && find NativeAdrenoMetal.bundle -print | sort) | tee "$OUT/bundle-tree.txt"

EXE_SHA=$(shasum -a 256 "$EXE" | awk '{print $1}')
PLIST_SHA=$(shasum -a 256 "$BUNDLE/Info.plist" | awk '{print $1}')
{
    echo "executable      $EXE_SHA  NativeAdrenoMetal.bundle/NativeAdrenoMetal"
    echo "info-plist      $PLIST_SHA  NativeAdrenoMetal.bundle/Info.plist"
} | tee "$OUT/sha256.txt"

tar -czf "$ARCHIVE" -C "$OUT" NativeAdrenoMetal.bundle
ARCHIVE_SHA=$(shasum -a 256 "$ARCHIVE" | awk '{print $1}')
echo "archive         $ARCHIVE_SHA  $(basename "$ARCHIVE")" | tee -a "$OUT/sha256.txt"

cat > "$OUT/addon-manifest.json" <<EOF
{
  "bundle": "NativeAdrenoMetal.bundle",
  "archive": "$(basename "$ARCHIVE")",
  "architecture": "${ARCH}",
  "ios_deployment_target": "${TARGET}",
  "iphoneos_sdk": "${SDK_VERSION}",
  "xcode": "${XCODE_VERSION}",
  "bundle_id": "org.blu-sharky.NativeAdrenoMetal",
  "metal_plugin_name": "NativeAdrenoMetal",
  "metal_plugin_class": "NativeAdrenoMetalDevice",
  "kernel_abi": {
    "version_selector": 0,
    "capabilities_selector": 1,
    "abi_version": 1,
    "reply_size": 32,
    "header": "NativeAdrenoMetalABI.h"
  },
  "executable_sha256": "${EXE_SHA}",
  "info_plist_sha256": "${PLIST_SHA}",
  "archive_sha256": "${ARCHIVE_SHA}",
  "cdhash": "${CDHASH:-unknown}",
  "git_commit": "${GITHUB_SHA:-unknown}",
  "github_run": "${GITHUB_RUN_ID:-local}"
}
EOF
cat "$OUT/addon-manifest.json"

echo "PASS: NativeAdrenoMetal.bundle ($ARCH) built, signed and packaged"
