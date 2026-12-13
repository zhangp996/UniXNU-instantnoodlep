#!/usr/bin/env bash
# boot-ufs147: frozen formal image.  Inputs are unixnu.local.toml plus the
# board.toml formal 10 kernel_args and the device defconfig; there is NO --config
# overlay, no KONA_*/XNU_*/UNIXNU_DIAGNOSTIC_AMFI environment, no safety switch
# and no kona-skip-ignition.  The owner-signed OS/SystemOS VerifiedRoot policies
# are linked into the kernel (build/ufs145-verified-root/libVerifiedRootProbe.a).
# Built locally under /opt/in2020/build.lock with JOBS=6, not flashed.
set -o pipefail
exec 9>/opt/in2020/build.lock
echo "[ufs147] waiting for lock" >&2
flock -w 7200 9 || { echo "[ufs147] lock timeout"; exit 75; }

DEV=/opt/in2020/ufs52b-dev
OUT=/opt/in2020/out-ufs52y
WORK="$OUT/instantnoodlep/ios-16.5-20F66/instantnoodlep"
KERNEL="$WORK/kernel/kernel.macho"
cd /opt/UniXNU || exit 1
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_DIAGNOSTIC_AMFI UNIXNU_UNIQUE_CHIP_ID JOBS
export JOBS=6

test -f "$DEV/build/ufs145-root-policies.json" \
  || { echo "[ufs147] run scripts/build-ufs145-root-policies.py first"; exit 1; }

echo "[ufs147] defconfig" >&2
./unixnu defconfig instantnoodlep_defconfig -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  > "$DEV/.build-ufs147-defconfig.log" 2>&1 \
  || { echo DEFCONFIG_FAIL; exit 1; }
grep -q 'libVerifiedRootProbe.a' "$WORK/.config" \
  || { echo "[ufs147] verified root archive missing from .config"; exit 1; }

# Frozen formal-set preflight: no overlay was passed and no diagnostic switch is
# allowed in the payload arguments.  The exact argument assertion runs after the
# payload step; this catches a stray environment/overlay before compiling.
[ -z "${UNIXNU_DIAGNOSTIC_AMFI:-}" ] || { echo "[ufs147] diagnostic AMFI switch set"; exit 1; }
[ -z "${KONA_OFFICIAL_DISPLAY:-}${KONA_APPLE_CLCD:-}${KONA_PURE:-}${XNU_NATIVE_PAN:-}" ] \
  || { echo "[ufs147] diagnostic KONA/XNU environment set"; exit 1; }

echo "[ufs147] kernel (owner VerifiedRoot policy linked)" >&2
./unixnu build kernel -D "$DEV" --os ios-16.5-20F66 --out "$OUT" -j 6 \
  > "$DEV/.build-ufs147-kernel.log" 2>&1 \
  || { echo KERNEL_FAIL; tail -80 "$DEV/.build-ufs147-kernel.log"; exit 1; }

echo "[ufs147] assert owner policy and consumer symbols" >&2
xcrun llvm-nm --defined-only "$KERNEL" > "$DEV/.build-ufs147-nm.log" 2>&1
for symbol in _verified_root_policies _verified_root_policy_count _verified_root_key \
              _vr_open _vr_verify_block _vr_xnu_crypto _native_ufs_device_authorized \
              _native_ufs_manifest_sha384 _native_ufs_print_media_inventory _native_ufs_block_authenticates \
              _native_owner_cache_authorized _native_owner_cache_root_recheck; do
  grep -q " $symbol\$" "$DEV/.build-ufs147-nm.log" \
    || { echo "SYMBOL_MISSING $symbol"; grep -i "${symbol#_}" "$DEV/.build-ufs147-nm.log"; exit 1; }
done
cat "$DEV/.build-ufs147-nm.log" | grep -E "_verified_root|_native_ufs_device_authorized" \
  > "$DEV/.build-ufs147-owner-symbols.log"

echo "[ufs147] payload (formal 10, no safety switches)" >&2
./unixnu build payload -D "$DEV" --os ios-16.5-20F66 --out "$OUT" -j 6 \
  > "$DEV/.build-ufs147-payload.log" 2>&1 \
  || { echo PAYLOAD_FAIL; tail -60 "$DEV/.build-ufs147-payload.log"; exit 1; }

python3 - "$WORK/payload/payload.json" <<'PY' || exit 1
import json, sys
record = json.load(open(sys.argv[1]))
args = record['kernel_args'].split()
formal = ['-v', 'debug=0x14e', 'boot-progress=1', '-no_slto_panic', 'kextlog=0xfff',
          'native-ufs-root=1', 'pmgr=2', 'qcom-usb-debug=1', 'smp=1', 'armcpu-spi-ipi=1']
if args != formal:
    raise SystemExit('formal argument set differs: ' + repr(args))
for absent in ('kona-allow-unverified', 'kona-cs-attach-nocheck', 'cs_debug',
               'kona-skip-ignition', 'amfi_get_out_of_my_way', 'serial=3', 'kona-publish-reverse'):
    if any(arg.split('=', 1)[0] == absent for arg in args):
        raise SystemExit('diagnostic argument present: ' + absent)
print('payload arguments: formal 10, no safety or ignition switch')
PY

echo "[ufs147] bootimg" >&2
python3 ./unixnu bootimg -D "$DEV" --os ios-16.5-20F66 --out "$OUT" \
  -o /opt/in2020/boot/boot-ufs147.img \
  > "$DEV/.build-ufs147-bootimg.log" 2>&1 \
  || { echo BOOTIMG_FAIL; tail -40 "$DEV/.build-ufs147-bootimg.log"; exit 1; }

echo "[ufs147] artifacts" >&2
md5sum "$KERNEL" "$WORK/payload/payload.img" /opt/in2020/boot/boot-ufs147.img \
  /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd
echo "[ufs147] owner policy expected/observed" >&2
python3 - "$DEV/build/ufs145-root-policies.json" <<'PY'
import json, sys
record = json.load(open(sys.argv[1]))
for name, entry in record['windows'].items():
    print(f"{name}: image_bytes={entry['image_bytes']} blocks={entry['blocks_verified']} "
          f"sha256={entry['image_sha256']} uuid={entry['volume_uuid']} "
          f"manifest_sha256={entry['manifest_sha256'][:16]} anchor={entry['trusted_key_sha256'][:16]}")
PY
if [ -n "$(git -C "$DEV" status --porcelain)" ]; then
  echo "[ufs147] git tree not clean" >&2
  git -C "$DEV" status --porcelain
  exit 1
fi
echo DONE
