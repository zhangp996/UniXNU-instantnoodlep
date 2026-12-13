#!/usr/bin/env bash
# boot-ufs138 firmware step (item 18/E6).
#
# The boot image consumes one fixed UEFI FD:
#   /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd
# built from /opt/in2020/uefi-instantnoodlep.  By default this script only
# verifies that provenance (commit + size + sha256) so a bootimg run cannot
# silently use a different volume; pass --build to rerun the EDK II build.
#
# bootimg reads the FD from unixnu.local.toml (fd = ...), not from an inline
# --fd flag, so the verified path is the one the image uses.
set -euo pipefail

DEV=/opt/in2020/ufs52b-dev
UEFI=/opt/in2020/uefi-instantnoodlep
OUT=/opt/in2020/uefi-build
FD="$OUT/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd"
WANT_SHA256=b5ed8475c4d324e13a8a805d8725285a61eb54c57be567cf8c4f1c081b2c7b4b
WANT_COMMIT=6d51b0a2fbb6e17ede87dec5d797b7b720bf6b5e

if [ "${1:-}" = "--build" ]; then
    exec 9>/opt/in2020/build.lock
    flock -w 7200 9 || { echo "firmware: lock timeout" >&2; exit 75; }
    cd /opt/UniXNU
    ./unixnu build firmware -D "$DEV" --uefi "$UEFI" --out "$OUT"
fi

test -f "$FD" || { echo "firmware: missing $FD" >&2; exit 1; }
size=$(stat -c %s "$FD")
sha=$(sha256sum "$FD" | cut -d' ' -f1)
commit=$(git -C "$UEFI" rev-parse HEAD)
echo "firmware: $FD"
echo "firmware: size=$size sha256=$sha"
echo "firmware: source=$UEFI commit=$commit"
[ "$size" = 4194304 ] || { echo "firmware: unexpected size" >&2; exit 1; }
[ "$sha" = "$WANT_SHA256" ] || { echo "firmware: FD hash changed; rebuild and update the record" >&2; exit 1; }
[ "$commit" = "$WANT_COMMIT" ] || { echo "firmware: UEFI checkout moved; update the record" >&2; exit 1; }
echo "firmware: provenance OK"
