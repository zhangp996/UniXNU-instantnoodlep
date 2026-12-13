# Payload inputs for ios-16.5-20F66

> **Non-build-input record.** UniXNU resolves `--os ios-16.5-20F66` from
> `profiles/os/ios-16.5-20F66` in the UniXNU checkout, not from this directory.
> This snapshot is kept for review only; the authoritative profile has the 8 GiB
> seed and the filled prelink (`slide = -0xdcc000`, the 29 explicit 16.5-list
> roots). Historical values
> below (for example `[payload.runtime] data_gib = 100` in `profile.toml`) are
> deliberately not the build inputs. See `README.md`.

## Source vs prelink

- Source: `xnu-8796.121.2` (`c54f35ca`), series `arch:patches/xnu-8796/series`
  (52/52 clean).
- Prelink target: the shipped `kernelcache.release.iphone10b` (8796.122.4);
  `[kernel.prelink] kernelcache_sha256` is its decompressed arm64 slice
  `e6fa75598f47b5a9460a60913e2ac8e4cd6cd60eb475bb31da65b68ffbcfdad5`.

## Done, verified

- Trust caches, all three pinned in `[payload] trust_cache_sha256`:
  - static `df0f60fd…` (66,265 B),
  - raw `trst` `a05cfb08…` (66,240 B; extracted from the IMG4
    `096-04088-077.dmg.trustcache`, first u32 is the trustcache v2 count),
  - Cryptex1 `501fa23c…` (1,511 B).
- APFS volume UUIDs (via `udif.py`): OS `97a3eb1a-5218-4936-bc85-9574ec2c8cc9`
  (container `c155fa03…`, volume `SydneyF20F66.D22D221OS`, live superblock xid 255),
  SystemOS `556915a0-5005-4de5-b3e4-6b489dbb4c1a` (container `9f4e10c2…`). The OS
  UUID is `[payload.adt] root_match_volume_uuid` and `[root] os_volume_uuid`. The
  earlier `95b5ac16-83b3-4a89-8368-6f44a0bd86d2` was a stale, checksum-invalid APSB
  fragment inside the same container (volume `arm64SURamDisk`) and never matched the
  live volume.
- IPSW DMG file hashes (the pin is the **file** hash, not the BuildManifest
  Digest): `096-04088-077.dmg = 64354ba3…3a3f290`,
  `096-04666-078.dmg = 2279bf44…8aafdd3`.
- userdata geometry from the device GPT: `first_lba 4133800`, `last_lba 30513146`,
  `lba_bytes 4096` (~100.6 GiB).
- product-id: not required (MobileGestalt identity uses model/target-type/
  product-name/idiom only).

## Payload size, load addresses and kernel arguments

These are the values the IN2020 bring-up images use (`board.toml`). `bootimg`
records them in `boot.json` and `payload.json`.

- **`[payload] size_mib = 128`.** Measured payload contents: the prelinked
  `kernel.macho` (about 55.9 MB; the exact size and sha256 are in
  `kernel/kernel.json` and `payload.json`),
  the delivered 8 GiB Data seed **1,032,320 B**, the raw trust cache **66,240 B**
  and the ADT (~13 KiB) — about **54.2 MiB**, so 128 MiB keeps more than 2x
  headroom. The old "kernel.macho can be up to ~200 MiB" comment was never
  measured for this profile (the prelinked kernel is ~53 MiB), 64 MiB leaves too
  little room, and 256 MiB doubles `boot.img` (273 MB) and the low-memory
  footprint without holding anything extra.
- **`[bootimg.image] ramdisk_offset = 0x02400000`.** The stock header layout puts
  the ramdisk at `0x01000000` and the device tree at `0x01f00000`, a 15 MiB
  window; a 128 MiB payload at `0x01000000` therefore covers the DTB. The ramdisk
  is relocated to the first 2 MiB boundary above a 4 MiB allowance for the DTB
  (`0x01f00000 + 4 MiB → 0x02400000`). The 128 MiB range
  `0x02400000..0x0a400000` ends before `USB30_PRIM` (`0x0a600000`), and
  `dtb_offset = 0x01f00000` stays the ABL's stock field offset. `bootimg verify`
  now rejects any image whose ramdisk range overlaps the DTB range; the
  equivalent vendor_boot flag is `--ramdisk-addr 0x2400000`.

  The firmware config would not have removed the need for that offset:
  `Resources/Configs/instantnoodlep.toml` only sets `[boot_image]
  header_version = 2` — no offsets and no pagesize — so the argparse defaults in
  `Resources/Scripts/mkbootimg.py` apply (`base 0x10000000`,
  `ramdisk_offset 0x01000000`, `dtb_offset 0x01f00000`), which is the same 15 MiB
  window. The reference 10-27 board sets no `[bootimg.image]` at all; its 180 MiB
  payload avoids the DTB only because that image appends the device tree to the
  kernel (`dtb_in_header` unset) and never declares a DTB load range. This board
  uses the validated header-v2 transport with the DTB in the header field, so the
  ranges do overlap unless the ramdisk is relocated.
- **`[payload] kernel_args`** (formal set, `board.toml`) = `-v debug=0x14e
  boot-progress=1 -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2
  qcom-usb-debug=1 smp=1 armcpu-spi-ipi=1`; `payload.json` and the
  packed menu carry the same line. Traced to `docs/zh/xnu/boot-arguments.md`:
  `-v` (line 38), `debug=0x14e` (line 40), `boot-progress` (line 45), `-no_slto_panic`
  (line 43, parsed at xnu-8796 `osfmk/kern/startup.c:474`), `kextlog=0xfff` (line 41,
  parsed at `libkern/c++/OSKext.cpp:926`), `native-ufs-root=1` and `pmgr=2` (line 59;
  the payload guard `check_native_root` requires exactly one `pmgr=2` and the kernel
  symbol `_sheng_pmgr_run`), `qcom-usb-debug=1` (component arg), `smp=1` (ArmCpu
  secondaries) and `armcpu-spi-ipi=1` (official GICD-pended-SPI IPI route).
  Compliance review E3 removed `kona-publish-reverse=1`, `cpumask=0xff`,
  `armcpu-self-ipi=1` and `build-tag=in2020` from the formal set; the risk and the
  removal conditions are recorded in `porting.toml` (diagnostics area).

  `boot-progress` is effective: `zzz-boot-progress.patch` is in the device series
  (`patches/xnu/series`), it parses `boot-progress` and `build-tag` (patch lines
  714/724), and `boot-progress=2` is the diagnostic overlay value (continuous),
  while the formal value is `1` (freeze after a stalled window). The diagnostic
  overlay `configs/diagnostic.toml` adds `boot-progress=2`, `build-tag=diag`,
  `amfi_get_out_of_my_way=1`, `kona-allow-unverified=1`, `kona-cs-attach-nocheck=1`
  and `cs_debug=1` only when `--config` selects it. Deliberately absent from the
  formal line: `serial=3` (line 39: no wired XNU UART) and
  `ml-timeout-lock-panic-scale=40` (no parser in xnu-8796.121.2 or in any selected
  patch; only `docs/devices/zizhan.md:153` uses it with its own platform patch, so
  it was dropped). The inert switches `kt_fixed_zones`, `disable-watchdogd`, `pmgr`,
  `gop-console` and `kona-cryptex-mount` have no parser in this build and were
  removed instead of being carried.
- **`[kernel.prelink] roots`** (core `profiles/os/ios-16.5-20F66/profile.toml`) —
  the iOS 16.5 boot-critical list from the official 16.5 port
  (`docs/devices/nx769j-xwsjjctz.md`): the 17.7.11 list without the codeless
  `com.apple.iokit.IOHIDEventDriver`, and without
  `com.apple.driver.AppleMobileFileIntegrity` for bring-up (the reference 10-27
  reports "AMFI: No PMGR?" until a PMGR provider exists) — 29 explicit roots.
  `plan()` pulls AMFI back through `IOHIDFamily`/`sandbox` `OSBundleLibraries`, and
  the MH_EXECUTE prelink path has no leading-`!` exclusion (`fileset_emit.py`
  only), so the emitted prelink still has **30 components with AMFI**. The formal
  path relies on the prelinked `com.apple.driver.ApplePMGR` nub satisfying AMFI's
  ConfigurationSettings init; the one-word AMFI init skip is diagnostic only and is
  applied when `UNIXNU_DIAGNOSTIC_AMFI=1` selects
  `[kernel.prelink] diagnostic_patches`. `amfi_get_out_of_my_way=1` is likewise a
  diagnostic boot argument, not part of the formal line.
- **`--unique-chip-id 0xa6cefefc`** — drawn at random on the host and then fixed
  for this installation (it is installation state, not a donation from Apple).
  The value is recorded in `payload.json` and in the runtime inputs record
  (`runtime/inputs.json`) together with its source, and is supplied through the
  local build input (`unixnu.local.toml`, `UNIXNU_UNIQUE_CHIP_ID` or
  `--unique-chip-id`). CI reads it only from the repository secret
  `UNIXNU_UNIQUE_CHIP_ID` (no workflow input exposes it in the Actions UI). Every
  rebuild of this installation must reuse it.
- **`[payload.runtime] gpu_addon = false`** — the first boot proves the kernel and
  Data handoff. The addon bundles GPU userspace binaries and extra trust entries
  for a GPU component this board does not build yet (`[components]` selects no
  GPU driver), so it is deferred instead of booting untested GPU code.

## Reproducibility

`/opt/in2020/boot/boot-audit.img` (2026-12-10) was packed while the `drivers/DarwinBoot`
submodule still carries unpushed local changes (+199/-18 in `DarwinBootPkg/Driver/
DarwinBoot.c`), so its `boot.json` now records **`reproducible: false`** with
`reproducible_reason: uncommitted changes in the build checkout: M drivers/DarwinBoot`.
This is a bring-up artifact, not a reproducible record: the image has to be rebuilt after
the window issue lands and the DarwinBoot changes are pushed, and only then should
`boot.json` report `reproducible: true`. The firmware volume in the image is also built
from `/opt/in2020/uefi-build` rather than from this checkout, so a reproducible image needs
both the DarwinBoot source and the firmware build inputs under version control.

## Delivered Data seed

The seed is installation state: keep `/opt/in2020/payload/data.dbr` and pass it to
every build of this installation. The first kernel build binds its APFS volume
UUID into the kernel configuration; later payload-only builds reuse it and refuse
a seed with a different UUID. Never regenerate it with `--init-data` for an
existing installation, and never treat an Actions cache or an artifact link as a
backup: keep the file itself.

The delivered seed is an **8 GiB** APFS container (`data_gib = 8`): first boot and
Setup do not need more, and the payload volume only carries the packed seed. The
earlier 100 GiB seed stays local as `/opt/in2020/payload/data.dbr.100g.bak` and is
not delivered. Regenerate the 8 GiB seed with the device repository's seed-only
workflow (`data-seed.yml`, inputs `os=ios-16.5-20F66`, `gib=8`; it reads the
platform seed from the repository secret `UNIXNU_UNIQUE_CHIP_ID`) or locally:

```sh
sudo python3 scripts/prepare-data-seed-ci.py --unixnu ../UniXNU --gib 8 --output data.dbr
```

Delivered artifact facts (`/opt/in2020/payload/data.dbr.json`):

- bytes `1,032,320`, sha256
  `58456fb4fa80aacc64234a26f26d7608f8e6e3efa6961d181ef0ac3c1ddb1663`;
- APFS volume UUID `EBCC2299-B76F-4E2A-ADE4-0A4D30D5180F` (bound to
  `CONFIG_XNU_OWNER_DATA_VOLUME_UUID` before the kernel build);
- `first_install = true`, `preserve_for_future_builds = true`,
  `launchd_disabled = ["com.apple.watchdogd"]`.

The earlier 100 GiB seed had `data_ramdisk_sha256`
`73d62ceb61fbb81e95caa30c755ddf937706de00679b4b4fe5be497a57088ede`; it is not the
delivered seed.

## Offsite copy

The delivered seed is also kept off the build hosts, because a one-day Actions
artifact is not a backup. It is stored as the draft release
`seed-ios-16.5-20F66-8gib` in `zhangp996/UniXNU-instantnoodlep` with the assets
`data.dbr`, `data.dbr.json` and `seed.log`. The release stays a draft so the
platform seed does not become public; download it with an authenticated `gh`:

```sh
gh release download seed-ios-16.5-20F66-8gib \
  --repo zhangp996/UniXNU-instantnoodlep --pattern data.dbr
sha256sum data.dbr
# 58456fb4fa80aacc64234a26f26d7608f8e6e3efa6961d181ef0ac3c1ddb1663
```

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
| payload (`bootimg`) | local | mkbootimg + BootShim clang |
| verify | local | manifest |
| `make-data-seed.py` (Data seed) | **macOS** | hdiutil + APFS mount + owners; the delivered seed came from the `data-seed` workflow |
| `seed-data-grow.py` | **macOS** | diskutil/hdiutil |
| AEA decrypt | **macOS** | macOS `aea` (not needed for this IPSW) |
| `runtime --init-data` | **macOS + kernel** | runtime builder + built kernel |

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
# -> out/.../kernel/kernel.macho (prelinked; 55,611,392 B for this build)

# 5. firmware (local; the validated path)
bash /mnt/c/Users/132/orca/workspaces/in2020-work/in2020-firmware/work/build_plain.sh
# -> /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd

# 6. package (local)
./unixnu package -D "$D" --os "$OS"

# 7. payload (local; kernel.macho + raw trust cache + the preserved Data seed)
./unixnu payload -D "$D" --os "$OS" \
  --kernel out/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.macho \
  --trust-cache /tmp/tc_raw.bin \
  --data-ramdisk /opt/in2020/payload/data.dbr \
  --unique-chip-id a6cefefc
# -> out/.../payload/payload.json (size_mib, unique_chip_id + source)

# 8. pack (local; ramdisk_offset/dtb_offset come from board.toml)
./unixnu bootimg -D "$D" --os "$OS" \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb \
  --ramdisk out/instantnoodlep/ios-16.5-20F66/instantnoodlep/payload/payload.img \
  -o /opt/in2020/boot/boot-local.img
# -> boot.json records size_mib, ramdisk_address and dtb_address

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

- `slide` / `roots` stay `TODO` in this snapshot's `profile.toml`; the
  authoritative `profiles/os/ios-16.5-20F66/profile.toml` has
  `slide = -0xdcc000` and the 31 roots.
- `--gpu-addon` — optional, deferred (see the reason above).
