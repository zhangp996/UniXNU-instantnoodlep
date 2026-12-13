#!/bin/bash
# SPDX-License-Identifier: MIT
#
# Host check of the plugin's "no kernel service" contract on the macOS runner:
# NativeAdrenoMetal.mm is compiled for the host with NAM_HOST_TEST (NSObject replaces
# Metal's private _MTLDevice), then -initWithAcceleratorPort: is called for port 0 and a
# bogus port. With no IOAcceleratorES service the plugin must return nil and survive.
#
# The job exports IPHONEOS_DEPLOYMENT_TARGET for the iOS bundles, and clang otherwise
# infers an iPhone target from it; this build pins the host triple explicitly and drops
# that variable, so it really is a macOS binary linked against the macOS SDK.
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
SRC="$ROOT/.github/addon"
OUT="$ROOT/build/hosttest"
MACOS_SDK=$(xcrun --sdk macosx --show-sdk-path)
MACOS_TARGET="$(uname -m)-apple-macos$(sw_vers -productVersion | cut -d. -f1).0"

rm -rf "$OUT"
mkdir -p "$OUT"

env -u IPHONEOS_DEPLOYMENT_TARGET xcrun --sdk macosx clang++ \
    -target "$MACOS_TARGET" \
    -isysroot "$MACOS_SDK" \
    -std=c++17 \
    -fobjc-arc \
    -O1 -g \
    -Wall -Wextra -Wno-unused-parameter \
    -DNAM_HOST_TEST \
    -o "$OUT/nil_test" \
    "$SRC/NativeAdrenoMetal.mm" \
    "$SRC/tests/nil_test.mm" \
    -framework Foundation

file "$OUT/nil_test"
# The plugin logs its refusal reason to stderr; the exit code is the assertion.
"$OUT/nil_test"

echo "PASS: plugin returns nil without a kernel IOAcceleratorES service"
