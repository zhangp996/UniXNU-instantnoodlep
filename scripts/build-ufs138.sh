#!/usr/bin/env bash
# boot-ufs138: formal verification image (item 18/E3 evidence).
#
# Formal kernel_args only (board.toml, 10 entries, no security or diagnostic
# switch): -v debug=0x14e boot-progress=1 -no_slto_panic kextlog=0xfff
# native-ufs-root=1 pmgr=2 qcom-usb-debug=1 smp=1 armcpu-spi-ipi=1.
#
# It exists to answer the E3 question on hardware: with cpumask=0xff and
# armcpu-self-ipi=1 removed, do all eight cores still reach their checkpoints?
# No KONA_*/XNU_*/UNIXNU_DIAGNOSTIC_AMFI environment and no diagnostic overlay
# is used; build inputs come from unixnu.local.toml.  The image is built, not
# flashed: the md5s and the clean-tree evidence go into
# docs/rectification-log.md.
set -o pipefail
exec 9>/opt/in2020/build.lock
echo "[ufs138] waiting for lock" >&2
flock -w 7200 9 || { echo "[ufs138] lock timeout"; exit 75; }

DEV=/opt/in2020/ufs52b-dev
OUT=/opt/in2020/out-ufs52y
cd /opt/UniXNU || exit 1
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_DIAGNOSTIC_AMFI UNIXNU_UNIQUE_CHIP_ID JOBS

echo "[ufs138] kernel (formal)" >&2
./unixnu build kernel -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  > "$DEV/.build-ufs138-kernel.log" 2>&1 \
  || { echo KERNEL_FAIL; exit 1; }
echo "[ufs138] payload (formal)" >&2
./unixnu build payload -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  > "$DEV/.build-ufs138-payload.log" 2>&1 \
  || { echo PAYLOAD_FAIL; exit 1; }
echo "[ufs138] bootimg (formal)" >&2
python3 ./unixnu bootimg -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  -o /opt/in2020/boot/boot-ufs138.img \
  > "$DEV/.build-ufs138-bootimg.log" 2>&1 \
  || { echo BOOTIMG_FAIL; exit 1; }
echo DONE
