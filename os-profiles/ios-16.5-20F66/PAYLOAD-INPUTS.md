# Payload inputs for ios-16.5-20F66

## Trust cache (stock) - available from the IPSW

| Item | Value |
| --- | --- |
| Member | `Firmware/096-04088-077.dmg.trustcache` (66,265 bytes) |
| sha256 | `df0f60fd05b7c312ad0fddb5c85d8adf97b487e8500518337bc4cbde3ca73ea7` |
| Cryptex1 trust cache | `Firmware/096-04666-078.dmg.trustcache` (1,511 bytes), sha256 `501fa23c4620e68e48b91bd2ba8d74251d4fbe37147290650cf717bbef619616` |

Both hashes equal the current `profile.toml` `[payload] trust_cache_sha256`
(verified by extracting the members and hashing them). `payload.py` compares the
sha256 of the file passed with `--trust-cache` against that list.

## Missing / not yet available

| Input | Used by | Source | IPSW or device? |
| --- | --- | --- | --- |
| `kernel.macho` | `unixnu payload` | built XNU kernel | separate kernel worker; not yet available |
| `--unique-chip-id` (8 hex) | ADT/images | platform seed, baked into the images | **not in the IPSW**; from the device/owner (`UNIXNU_UNIQUE_CHIP_ID`), stored in no repository |
| `--data-ramdisk` (Data seed `.dbr`) | userdata root | `unixnu userdata` / `--init-data` | needs the device's Data partition or a seed run; the stock IPSW does not carry the user's Data |
| `--owner-trust-cache` | payload trust bundle | generated from the IPSW caches plus the owner bundle | tool builds it from the IPSW; owner additions from the device |
| `--gpu-addon` | GPU firmware addon | Adreno firmware from the OS/device | optional for a first boot |
| `--kernel-sdk` / `--kernel-tools` | kernel build | iPhoneOS SDK + toolchain | not in the IPSW; part of the kernel build |
| `[root] os_volume_uuid` | root policy | SystemOS APFS volume UUID from `096-04666-078.dmg` | **yes**, extract from the IPSW |
| `[adt.product.bytes] product-id` | ADT product identity | libMobileGestalt product table | **yes**, extract from the IPSW |
| `[[block_slice]]` GPT names | block slices | the device's own GPT | device, not the IPSW |
| payload volume size (192 MiB) | `unixnu payload` | must fit the kernel and files | decide once the kernel size is known |

## Obtainable right now

- IPSW: `--ipsw /mnt/c/Users/132/Downloads/iPhone10,3,iPhone10,6_16.5_20F66_Restore.ipsw`.
- Stock trust cache: the hash above matches the profile.
- Device identity (product/board/chip/device_class): already in `profile.toml`
  and `[adt]` (iPhone10,3 / d22ap / 0x8015 / 0x06).
