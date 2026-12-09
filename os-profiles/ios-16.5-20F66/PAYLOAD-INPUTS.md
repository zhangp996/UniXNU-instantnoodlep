# Payload inputs for ios-16.5-20F66

## Source vs prelink

- Source: `xnu-10063.141.1` (Darwin 23.6.0); the shared `profiles/arch/arm64`
  series applies to it as-is.
- Prelink target: the shipped `kernelcache.release.iphone10b`
  (`xnu-8796.122.4`, Darwin 22.5.0); `kernelcache_sha256` is its decompressed
  arm64-slice hash `e6fa75598f47b5a9460a60913e2ac8e4cd6cd60eb475bb31da65b68ffbcfdad5`.

## Done, verified

### Trust cache

| Item | Value |
| --- | --- |
| Member | `Firmware/096-04088-077.dmg.trustcache` (66,265 bytes) |
| sha256 | `df0f60fd05b7c312ad0fddb5c85d8adf97b487e8500518337bc4cbde3ca73ea7` |
| Cryptex1 trust cache | `Firmware/096-04666-078.dmg.trustcache` (1,511 bytes), sha256 `501fa23c4620e68e48b91bd2ba8d74251d4fbe37147290650cf717bbef619616` |

Both equal `profile.toml` `[payload] trust_cache_sha256`.

### APFS volume UUIDs

Extracted with `scripts/unixnu/udif.py`. The OS image was streamed: only the
first ~43 MB were buffered until the APSB volume superblock appeared.

| Image | Container UUID | Volume UUID (APSB) | Used for |
| --- | --- | --- | --- |
| `096-04088-077.dmg` (OS) | `c155fa03-68f4-42b0-8117-1915b6aa8e4c` | **`95b5ac16-83b3-4a89-8368-6f44a0bd86d2`** | `[payload.adt] root_match_volume_uuid`, `[root] os_volume_uuid` |
| `096-04666-078.dmg` (SystemOS) | `9f4e10c2-1172-41f9-9e8d-8ab922625fc9` | `556915a0-5005-4de5-b3e4-6b489dbb4c1a` | cryptex system volume |

### userdata geometry

From the device `/dev/block/sda` main GPT (LBA1 at offset 4096, entry array at
LBA2, 32 entries of 128 bytes, logical block 4096):

- `first_lba = 4133800`
- `last_lba = 30513146`
- `lba_bytes = 4096`
- capacity `(30513146 - 4133800 + 1) * 4096` = **~100.6 GiB**; use `data_gib`
  100 or less for the first seed.
- reference entries: `persist 8..8199`, `metadata 4031400..4035495`.

### product-id

Not required (the MobileGestalt identity uses model/target-type/product-name/
artwork-device-idiom only).

## Pending

| Field | Source | Status |
| --- | --- | --- |
| `--data-ramdisk` (Data seed `.dbr`) | `data-seed` workflow on macOS CI (`gib=8`, seed-only, no kernel); `/opt/in2020/payload/data.dbr` | delivered; the kernel build binds its APFS volume UUID |
| `kernel.macho` | kernel worker | not yet |
| `--unique-chip-id` | `a6cefefc` (repo secret `UNIXNU_UNIQUE_CHIP_ID`) | fixed by the owner, not in the repository |
| `--owner-trust-cache` | tool-generated from the IPSW caches + owner bundle | needs the kernel path |
| `--gpu-addon` | Adreno firmware from the OS/device | optional for a first boot |
| `--kernel-sdk`/`--kernel-tools` | kernel build | not in the IPSW |

## Local (Linux/WSL) vs macOS-only

| Step | Where | Why |
| --- | --- | --- |
| deps: fetch, IPSW extract | **local** | `udif.py` reads UDIF/raw on Linux; the kernelcache is LZFSE (`lzfse`), not AEA |
| preflight: defconfig | **local** | pure config |
| patches: resolve/apply | **local** | `git apply` on the fetched source |
| build kernel | **local** (kernel worker) | clang/EDK2 toolchain |
| build firmware | **local** | `build_plain.sh` / `unixnu firmware` (EDK2) |
| build package | **local** | device package |
| userdata (`userdata-root.img`) | **local** | `userdata.py` uses `udif.py` on Linux |
| pack (`bootimg`) | **local** | mkbootimg + BootShim clang |
| verify | **local** | manifest check |
| `make-data-seed.py` (Data seed) | **macOS** | `hdiutil` + APFS mount + file owners |
| `seed-data-grow.py` | **macOS** | `diskutil apfs resizeContainer` + `hdiutil` |
| AEA decryption | **macOS** | macOS `aea`; not needed for this IPSW (kernelcache is LZFSE, OS/SystemOS are UDIF) |
| `runtime --init-data` | **macOS + kernel** | needs `data_seed_tool` (make-data-seed) and a built kernel |

## Sizes

- payload FAT volume: **256 MiB**.
- boot image: 4 MiB FD + shim + payload ramdisk; `[bootimg] max_image_bytes`
  is unset.

## Local payload rebuild with the Data seed

The seed is installation state: keep `/opt/in2020/payload/data.dbr` and pass it to
every build of this installation. The first kernel build binds the seed's APFS
volume UUID into the kernel configuration; later payload-only builds reuse it and
refuse a seed with a different UUID. Never regenerate it with `--init-data` for an
existing installation, and never treat an Actions cache or an artifact link as a
backup: keep the file itself.

The delivered seed is an **8 GiB** APFS container (`data_gib = 8`): first boot and
Setup do not need more, and the payload volume only carries the packed seed. The
earlier 100 GiB seed stays local as `/opt/in2020/payload/data.dbr.100g.bak` and is
not delivered. Regenerate the 8 GiB seed with the device repository's seed-only
workflow (`data-seed.yml`, inputs `os=ios-16.5-20F66`, `gib=8`; it reads the platform
seed from the repository secret) or locally:

```sh
sudo python3 scripts/prepare-data-seed-ci.py --unixnu ../UniXNU --gib 8 --output data.dbr
```

```sh
# from the device repository: the full packaging path with the preserved seed
scripts/package.sh --os ios-16.5-20F66 --uefi ../uefi-instantnoodlep \
  --data-ramdisk /opt/in2020/payload/data.dbr

# or from the UniXNU checkout, payload only
./unixnu build payload -D /opt/in2020/UniXNU-instantnoodlep --os ios-16.5-20F66 \
  --data-ramdisk /opt/in2020/payload/data.dbr
```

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
