# Payload inputs for ios-16.5-20F66

## Source vs prelink

- Source: `xnu-8796.121.2` (`c54f35ca`), series `arch:patches/xnu-8796/series`
  (52/52 clean).
- Prelink target: the shipped `kernelcache.release.iphone10b` (8796.122.4);
  `[kernel.prelink] kernelcache_sha256` is its decompressed arm64 slice
  `e6fa75598f47b5a9460a60913e2ac8e4cd6cd60eb475bb31da65b68ffbcfdad5`.

## Done, verified

- Trust caches: static `df0f60fd…` (66,265 B) and Cryptex1 `501fa23c…` (1,511 B),
  both equal `[payload] trust_cache_sha256`.
- APFS volume UUIDs (via `udif.py`): OS `95b5ac16-83b3-4a89-8368-6f44a0bd86d2`
  (container `c155fa03…`), SystemOS `556915a0-5005-4de5-b3e4-6b489dbb4c1a`
  (container `9f4e10c2…`). OS UUID is `[payload.adt] root_match_volume_uuid` and
  `[root] os_volume_uuid`.
- IPSW DMG file hashes (the pin is the **file** hash, not the BuildManifest
  Digest): `096-04088-077.dmg = 64354ba3…3a3f290`,
  `096-04666-078.dmg = 2279bf44…8aafdd3`.
- userdata geometry from the device GPT: `first_lba 4133800`, `last_lba 30513146`,
  `lba_bytes 4096` (~100.6 GiB).
- product-id: not required (MobileGestalt identity uses model/target-type/
  product-name/idiom only).

## Local vs macOS

| Step | Where | Tool |
| --- | --- | --- |
| deps / IPSW extract | local | `udif.py` (UDIF/raw) + `lzfse`; no AEA for this IPSW |
| preflight / defconfig | local | pure config |
| patches | local | `git apply` |
| build kernel | local (kernel worker) | clang toolchain |
| build firmware | local | EDK2 (`build_plain.sh` / `unixnu firmware`) |
| build package | local | device package |
| userdata (`userdata-root.img`) | local | `userdata.py` via `udif.py` |
| pack (`bootimg`) | local | mkbootimg + BootShim clang |
| verify | local | manifest |
| `make-data-seed.py` (Data seed) | **macOS** | hdiutil + APFS mount + owners |
| `seed-data-grow.py` | **macOS** | diskutil/hdiutil |
| AEA decrypt | **macOS** | macOS `aea` (not needed for this IPSW) |
| `runtime --init-data` | **macOS + kernel** | seed tool + built kernel |

## Executable local checklist

All commands run from `/opt/UniXNU`; the device repository is
`/opt/in2020/UniXNU-instantnoodlep`; output root is
`/opt/UniXNU/out/instantnoodlep/ios-16.5-20F66/instantnoodlep/`.

```sh
# 0. environment
D=/opt/in2020/UniXNU-instantnoodlep
OS=ios-16.5-20F66
IPSW=/mnt/c/Users/132/Downloads/iPhone10,3,iPhone10,6_16.5_20F66_Restore.ipsw
UEFI=/opt/in2020/uefi-instantnoodlep

# 1. deps (fetch sources + extract IPSW members)
./unixnu fetch -D "$D" --os "$OS" --ipsw "$IPSW"
# -> unixnu.lock, out/feeds/*, out/ipsw/20F66/*

# 2. preflight (select defconfig, write .config)
./unixnu defconfig -D "$D" --os "$OS" instantnoodlep_defconfig
# -> out/instantnoodlep/ios-16.5-20F66/instantnoodlep/.config

# 3. patches (resolve/validate; 52 patches)
./unixnu status -D "$D" --os "$OS"

# 4. kernel (kernel worker; local)
./unixnu build kernel -D "$D" --os "$OS" --ipsw "$IPSW"
# -> out/.../kernel/kernel.macho (prelinked)

# 5. firmware (local; the validated path)
bash /mnt/c/Users/132/orca/workspaces/in2020-work/in2020-firmware/work/build_plain.sh
# -> /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd

# 6. package (local)
./unixnu package -D "$D" --os "$OS"

# 7. payload (local; needs kernel.macho + trust cache)
./unixnu payload -D "$D" --os "$OS" \
  --kernel out/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.macho \
  --trust-cache /tmp/096-04088-077.dmg.trustcache
# -> out/.../payload/payload.img (Data seed data.dbr needs macOS)

# 8. pack (local)
./unixnu bootimg -D "$D" --os "$OS" \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  -o /opt/in2020/boot/boot-local.img
# -> /opt/in2020/boot/boot-local.img (header v2, dtb in header)

# 9. verify (local)
# boot.json next to the image; package.manifest.json under out/.../package/

# 10. userdata (local; done)
./unixnu userdata -D "$D" --os "$OS" --ipsw "$IPSW"
# -> out/.../userdata/userdata-root.img (8,357,150,720 B)
# -> out/.../userdata/userdata-root.json
```

### userdata-root.img (produced locally)

- Path: `out/instantnoodlep/ios-16.5-20F66/instantnoodlep/userdata/userdata-root.img`
- Size: **8,357,150,720** bytes
- sha256: `818e4e37bc9061ac8f5a2103234adb1c1b945fa1f2f4255ac148731b9ebf2631`
- `userdata-root.json`: windows OS @0x100000 (5,628,790,272 B) and SystemOS
  @0x14fa00000 (2,726,297,600 B); `userdata_bytes` 108,049,805,312 (~100.6 GiB);
  `flash_command: fastboot flash userdata …`.

## Pending

- `kernel.macho` — kernel worker (8796.121.2 + 52 series).
- `data.dbr` / grow — macOS (`make-data-seed.py`, `seed-data-grow.py`).
- `--unique-chip-id` — `a6cefefc` (secret, not in the repository).
- `--gpu-addon` — optional, deferred.
