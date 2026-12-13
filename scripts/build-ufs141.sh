#!/usr/bin/env bash
# boot-ufs141: ufs138 formal arguments + the five ufs140 switches + the two
# board/serial arguments from the working ufs136 image (kona-skip-ignition=1,
# serial=3).
#
# ufs140 on-device: cpus=8 avail=8 run=7 but "AMFI: No PMGR?" persisted.  The
# working ufs136 comparison shows kona-skip-ignition=1 and serial=3 were also
# removed by E3.  ufs141 keeps the formal 10 arguments and adds only the seven
# overlay switches.  Built locally, not flashed.
set -o pipefail
exec 9>/opt/in2020/build.lock
echo "[ufs141] waiting for lock" >&2
flock -w 7200 9 || { echo "[ufs141] lock timeout"; exit 75; }

DEV=/opt/in2020/ufs52b-dev
OUT=/opt/in2020/out-ufs52y
OVERLAY="$DEV/configs/ufs141-sec.toml"
[ -f "$OVERLAY" ] || { echo "[ufs141] diagnostic overlay removed in the ufs147 freeze; the recipe is preserved in git history and the frozen formal recipe is scripts/build-ufs147.sh"; exit 1; }
cd /opt/UniXNU || exit 1
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_UNIQUE_CHIP_ID JOBS

echo "[ufs141] kernel" >&2
./unixnu build kernel -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" > "$DEV/.build-ufs141-kernel.log" 2>&1 \
  || { echo KERNEL_FAIL; exit 1; }
echo "[ufs141] payload" >&2
./unixnu build payload -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" > "$DEV/.build-ufs141-payload.log" 2>&1 \
  || { echo PAYLOAD_FAIL; exit 1; }
echo "[ufs141] bootimg" >&2
python3 ./unixnu bootimg -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" -o /opt/in2020/boot/boot-ufs141.img \
  > "$DEV/.build-ufs141-bootimg.log" 2>&1 \
  || { echo BOOTIMG_FAIL; exit 1; }
echo DONE
