#!/usr/bin/env bash
# boot-ufs142: ufs141's 17 payload arguments plus the one-word
# scripts/patch-amfi-skip-init.py rewrite of the AMFI ConfigurationSettings
# "No PMGR?" branch.  ufs141 on-device booted eight cores and reached
# init-with-data-volume but still panicked because its build script never ran
# the patch.  Built locally, not flashed.
set -o pipefail
exec 9>/opt/in2020/build.lock
echo "[ufs142] waiting for lock" >&2
flock -w 7200 9 || { echo "[ufs142] lock timeout"; exit 75; }

DEV=/opt/in2020/ufs52b-dev
OUT=/opt/in2020/out-ufs52y
WORK="$OUT/instantnoodlep/ios-16.5-20F66/instantnoodlep"
KERNEL="$WORK/kernel/kernel.macho"
OVERLAY="$DEV/configs/ufs142-sec.toml"
[ -f "$OVERLAY" ] || { echo "[ufs142] diagnostic overlay removed in the ufs147 freeze; the recipe is preserved in git history and the frozen formal recipe is scripts/build-ufs147.sh"; exit 1; }
cd /opt/UniXNU || exit 1
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_UNIQUE_CHIP_ID JOBS

echo "[ufs142] kernel" >&2
./unixnu build kernel -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" > "$DEV/.build-ufs142-kernel.log" 2>&1 \
  || { echo KERNEL_FAIL; exit 1; }

# Validate the expected original instruction first; a mismatched kernel must stop
# the build instead of shipping an unpatched AMFI.
echo "[ufs142] amfi patch (dry-run)" >&2
python3 scripts/patch-amfi-skip-init.py "$KERNEL" --dry-run \
  > "$DEV/.build-ufs142-amfi-dryrun.log" 2>&1 \
  || { echo AMFI_DRYRUN_FAIL; cat "$DEV/.build-ufs142-amfi-dryrun.log"; exit 1; }
grep -q -- '-> 0x17ffffd6' "$DEV/.build-ufs142-amfi-dryrun.log" \
  || { echo AMFI_DRYRUN_UNEXPECTED; cat "$DEV/.build-ufs142-amfi-dryrun.log"; exit 1; }
echo "[ufs142] amfi patch (apply)" >&2
python3 scripts/patch-amfi-skip-init.py "$KERNEL" \
  > "$DEV/.build-ufs142-amfi.log" 2>&1 \
  || { echo AMFI_PATCH_FAIL; cat "$DEV/.build-ufs142-amfi.log"; exit 1; }

echo "[ufs142] payload" >&2
./unixnu build payload -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" > "$DEV/.build-ufs142-payload.log" 2>&1 \
  || { echo PAYLOAD_FAIL; exit 1; }
echo "[ufs142] bootimg" >&2
python3 ./unixnu bootimg -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" -o /opt/in2020/boot/boot-ufs142.img \
  > "$DEV/.build-ufs142-bootimg.log" 2>&1 \
  || { echo BOOTIMG_FAIL; exit 1; }
echo DONE
