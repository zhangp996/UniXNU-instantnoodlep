#!/usr/bin/env bash
# boot-ufs144: ufs143 (official AMFI PMGR route: CONFIG_XNU_SHENG_PMGR=1 +
# drivers/PMGRNub + patches/xnu/zzz-sheng-platform-power.patch, AMFI word unpatched)
# plus the one documented diagnostic switch kona-skip-ignition=1.  ufs143 on
# hardware had panic=0 and AMFI passed without the one-word patch, but boot task
# stayed 0 because pid1 blocked in sysctl security.mac.img4.ignition_blob after
# the switch was removed.  amfi_get_out_of_my_way=1 stays deleted and
# patch-amfi-skip-init.py is still never applied.  Built locally under
# /opt/in2020/build.lock with JOBS=6, not flashed.
set -o pipefail
exec 9>/opt/in2020/build.lock
echo "[ufs144] waiting for lock" >&2
flock -w 7200 9 || { echo "[ufs144] lock timeout"; exit 75; }

DEV=/opt/in2020/ufs52b-dev
OUT=/opt/in2020/out-ufs52y
WORK="$OUT/instantnoodlep/ios-16.5-20F66/instantnoodlep"
KERNEL="$WORK/kernel/kernel.macho"
OVERLAY="$DEV/configs/ufs144-sec.toml"
[ -f "$OVERLAY" ] || { echo "[ufs144] diagnostic overlay removed in the ufs147 freeze; the recipe is preserved in git history and the frozen formal recipe is scripts/build-ufs147.sh"; exit 1; }
cd /opt/UniXNU || exit 1
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_UNIQUE_CHIP_ID JOBS
export JOBS=6

echo "[ufs144] defconfig" >&2
./unixnu defconfig instantnoodlep_defconfig -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  > "$DEV/.build-ufs144-defconfig.log" 2>&1 \
  || { echo DEFCONFIG_FAIL; exit 1; }

# Configuration source of truth = configs/instantnoodlep_defconfig, regenerated
# into the out-tree .config by the defconfig step above.  The append below is an
# out-tree repair only: an out tree configured before the PMGR switch existed
# keeps the switch so `unixnu build kernel` (which reads .config) links the
# official provider.
CONFIG="$WORK/.config"
grep -q '^CONFIG_XNU_SHENG_PMGR=y$' "$CONFIG" 2>/dev/null \
  || printf '\nCONFIG_XNU_SHENG_PMGR=y\n' >> "$CONFIG"

echo "[ufs144] kernel" >&2
./unixnu build kernel -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" -j 6 > "$DEV/.build-ufs144-kernel.log" 2>&1 \
  || { echo KERNEL_FAIL; exit 1; }

# The official route must leave the AMFI ConfigurationSettings word untouched;
# if this prints "already patched", the build was not on the official path.
echo "[ufs144] assert AMFI is unpatched" >&2
python3 scripts/patch-amfi-skip-init.py "$KERNEL" --dry-run \
  > "$DEV/.build-ufs144-amfi-dryrun.log" 2>&1 \
  || { echo AMFI_DRYRUN_FAIL; cat "$DEV/.build-ufs144-amfi-dryrun.log"; exit 1; }
grep -q -- '0x9400634b ->' "$DEV/.build-ufs144-amfi-dryrun.log" \
  || { echo AMFI_STILL_PATCHED; cat "$DEV/.build-ufs144-amfi-dryrun.log"; exit 1; }

echo "[ufs144] payload" >&2
./unixnu build payload -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" -j 6 > "$DEV/.build-ufs144-payload.log" 2>&1 \
  || { echo PAYLOAD_FAIL; exit 1; }
echo "[ufs144] bootimg" >&2
python3 ./unixnu bootimg -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  --config "$OVERLAY" -o /opt/in2020/boot/boot-ufs144.img \
  > "$DEV/.build-ufs144-bootimg.log" 2>&1 \
  || { echo BOOTIMG_FAIL; exit 1; }

echo "[ufs144] artifacts" >&2
md5sum "$KERNEL" "$WORK/payload/payload.img" /opt/in2020/boot/boot-ufs144.img \
  /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd
echo DONE
