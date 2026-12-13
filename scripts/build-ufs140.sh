#!/usr/bin/env bash
# boot-ufs140: ufs138 formal arguments + the four E3 switches + kona-publish-reverse.
#
# ufs139 proved the eight-core path (cpus=8 avail=8 run=7) and then panicked at
# "AMFI: No PMGR?" because kona-publish-reverse=1 was removed with E3.  ufs140
# keeps the same formal 10 arguments and adds only the five diagnostic switches
# from configs/ufs140-sec.toml.  Purpose: full boot (8 cores, boot task, no
# panic, userland) on the current unverified root.  Built locally, not flashed.
set -o pipefail
exec 9>/opt/in2020/build.lock
echo "[ufs140] waiting for lock" >&2
flock -w 7200 9 || { echo "[ufs140] lock timeout"; exit 75; }

DEV=/opt/in2020/ufs52b-dev
OUT=/opt/in2020/out-ufs52y
OVERLAY="$DEV/configs/ufs140-sec.toml"
[ -f "$OVERLAY" ] || { echo "[ufs140] diagnostic overlay removed in the ufs147 freeze; the recipe is preserved in git history and the frozen formal recipe is scripts/build-ufs147.sh"; exit 1; }
cd /opt/UniXNU || exit 1
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_UNIQUE_CHIP_ID JOBS

echo "[ufs140] kernel" >&2
./unixnu build kernel -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" > "$DEV/.build-ufs140-kernel.log" 2>&1 \
  || { echo KERNEL_FAIL; exit 1; }
echo "[ufs140] payload" >&2
./unixnu build payload -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" > "$DEV/.build-ufs140-payload.log" 2>&1 \
  || { echo PAYLOAD_FAIL; exit 1; }
echo "[ufs140] bootimg" >&2
python3 ./unixnu bootimg -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" -o /opt/in2020/boot/boot-ufs140.img \
  > "$DEV/.build-ufs140-bootimg.log" 2>&1 \
  || { echo BOOTIMG_FAIL; exit 1; }
echo DONE
