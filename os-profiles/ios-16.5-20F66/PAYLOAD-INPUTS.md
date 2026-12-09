# Payload inputs for ios-16.5-20F66

## Done, verified from the IPSW

### Trust cache

| Item | Value |
| --- | --- |
| Member | `Firmware/096-04088-077.dmg.trustcache` (66,265 bytes) |
| sha256 | `df0f60fd05b7c312ad0fddb5c85d8adf97b487e8500518337bc4cbde3ca73ea7` |
| Cryptex1 trust cache | `Firmware/096-04666-078.dmg.trustcache` (1,511 bytes), sha256 `501fa23c4620e68e48b91bd2ba8d74251d4fbe37147290650cf717bbef619616` |

Both equal `profile.toml` `[payload] trust_cache_sha256` (recomputed from the
extracted members). `payload.py` compares the sha256 of the `--trust-cache` file
against that list.

### APFS volume UUIDs

Extracted with `scripts/unixnu/udif.py` (no hdiutil/dmg2img on Linux). The OS
image was streamed: only the first ~43 MB were buffered until the APSB volume
superblock appeared, nothing was fully extracted.

| Image | Container UUID | Volume UUID (APSB) | Used for |
| --- | --- | --- | --- |
| `096-04088-077.dmg` (OS) | `c155fa03-68f4-42b0-8117-1915b6aa8e4c` | **`95b5ac16-83b3-4a89-8368-6f44a0bd86d2`** | `[payload.adt] root_match_volume_uuid` and `[root] os_volume_uuid` |
| `096-04666-078.dmg` (SystemOS/cryptex) | `9f4e10c2-1172-41f9-9e8d-8ab922625fc9` | `556915a0-5005-4de5-b3e4-6b489dbb4c1a` | cryptex system volume, not the root match |

### product-id

Not required. The MobileGestalt identity uses `model`, `target-type`,
`product-name` and `artwork-device-idiom` only; there is no 20-byte product-id
in the documented identity. The `[adt.product.bytes]` entry was removed.

## Pending (source recorded, blocked on the device/kernel)

| Field | Source | Status |
| --- | --- | --- |
| `[userdata] first_lba/last_lba/lba_bytes` | the device GPT `userdata` entry | phone not connected; the coordinator dumps the GPT |
| `[[block_slice]]` GPT names | the device's own GPT | same dump |
| `--data-ramdisk` (Data seed `.dbr`) | `unixnu userdata --init-data` | base seed only; the grow step needs macOS hdiutil, so do not grow on Linux |
| `kernel.macho` | kernel worker | not yet |
| `--unique-chip-id` (8 hex) | device/owner; `UNIXNU_UNIQUE_CHIP_ID` | do not invent one |
| `--owner-trust-cache` | tool-generated from the IPSW caches + owner bundle | needs the kernel path |
| `--gpu-addon` | Adreno firmware from the OS/device | optional for a first boot |
| `--kernel-sdk`/`--kernel-tools` | kernel build | not in the IPSW |

## Sizes

- payload FAT volume: **256 MiB** (`[payload] size_mib = 256`) - a kernel up to
  ~200 MiB does not fit 192 MiB; 256 leaves room for the kernel and files.
- boot image: 4 MiB FD + shim + payload ramdisk; `[bootimg] max_image_bytes` is
  unset.
