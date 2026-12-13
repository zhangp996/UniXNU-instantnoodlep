#!/usr/bin/env bash
# boot-ufs139: ufs138 formal arguments + the four E3 security switches only.
#
# ufs138 (formal, no switches) panicked at bsd/vfs/vfs_syscalls.c:1509
# "rootvp not authenticated after mounting" on the current unverified root
# volume.  ufs139 keeps the same 10 formal arguments and adds only
# amfi_get_out_of_my_way=1, kona-allow-unverified=1, kona-cs-attach-nocheck=1
# and cs_debug=1 through configs/ufs139-sec.toml.  Purpose: on-device 8-core
# check (cpu0..7 checkpoints and armcpu-spi-ipi=1 SPI 1008..1015 delivery)
# before the rootauth point.  Built locally, not flashed by this script.
set -o pipefail
exec 9>/opt/in2020/build.lock
echo "[ufs139] waiting for lock" >&2
flock -w 7200 9 || { echo "[ufs139] lock timeout"; exit 75; }

DEV=/opt/in2020/ufs52b-dev
OUT=/opt/in2020/out-ufs52y
OVERLAY="$DEV/configs/ufs139-sec.toml"
[ -f "$OVERLAY" ] || { echo "[ufs139] diagnostic overlay removed in the ufs147 freeze; the recipe is preserved in git history and the frozen formal recipe is scripts/build-ufs147.sh"; exit 1; }
cd /opt/UniXNU || exit 1
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_UNIQUE_CHIP_ID JOBS

echo "[ufs139] kernel" >&2
./unixnu build kernel -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" > "$DEV/.build-ufs139-kernel.log" 2>&1 \
  || { echo KERNEL_FAIL; exit 1; }
echo "[ufs139] payload" >&2
./unixnu build payload -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" > "$DEV/.build-ufs139-payload.log" 2>&1 \
  || { echo PAYLOAD_FAIL; exit 1; }
echo "[ufs139] bootimg" >&2
python3 ./unixnu bootimg -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" -o /opt/in2020/boot/boot-ufs139.img \
  > "$DEV/.build-ufs139-bootimg.log" 2>&1 \
  || { echo BOOTIMG_FAIL; exit 1; }
echo DONE
