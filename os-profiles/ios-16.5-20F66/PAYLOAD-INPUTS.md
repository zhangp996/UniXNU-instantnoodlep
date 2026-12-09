# Payload inputs for ios-16.5-20F66

## Trust cache (stock) - done, verified from the IPSW

| Item | Value |
| --- | --- |
| Member | `Firmware/096-04088-077.dmg.trustcache` (66,265 bytes) |
| sha256 | `df0f60fd05b7c312ad0fddb5c85d8adf97b487e8500518337bc4cbde3ca73ea7` |
| Cryptex1 trust cache | `Firmware/096-04666-078.dmg.trustcache` (1,511 bytes), sha256 `501fa23c4620e68e48b91bd2ba8d74251d4fbe37147290650cf717bbef619616` |

Both hashes equal `profile.toml` `[payload] trust_cache_sha256` (recomputed from
the extracted members). `payload.py` compares the sha256 of the `--trust-cache`
file against that list.

## Extraction pending (source and method recorded)

| Field | Source | Method | Status |
| --- | --- | --- | --- |
| `[root] os_volume_uuid` | SystemOS APFS volume in `096-04666-078.dmg` | decompress the UDIF and read the `APSB` volume superblock UUID | blocked: no `dmg2img`/`hdiutil` on this Linux host; `unixnu ipsw info` lists members but not the volume UUID |
| `[adt.product.bytes] product-id` (20 bytes) | libMobileGestalt product table in the IPSW | extract the dyld shared cache and read the MG product entry for D22AP | blocked: needs a dyld-cache parser not present here |
| `[[block_slice]]` GPT names | the device's own GPT | `sgdisk -p` / `parted` on the phone, or a GPT dump | pending: `/opt/in2020/data` carries only `/proc/partitions`, not GPT names |
| `--data-ramdisk` (Data seed `.dbr`) | `unixnu userdata --init-data` | `unixnu userdata --init-data --ipsw <ipsw> --unique-chip-id <hex> ...` | blocked: `--init-data` requires the built kernel |

## Sizes

- payload FAT volume today: **192 MiB**.
- A kernel up to **200 MiB** does not fit 192 MiB. Recommend **256 MiB**
  (`[payload] size_mib = 256`), leaving ~50 MiB for the kernel plus files; use
  320 MiB if the unstripped kernel proves larger.
- The boot image then is ~4 MiB FD + shim + the payload ramdisk; confirm
  `[bootimg] max_image_bytes` is unset (it is) or large enough.

## Still missing (not in the IPSW)

| Input | Source | Notes |
| --- | --- | --- |
| `kernel.macho` | kernel worker | blocks payload, prelink and `--init-data` |
| `--unique-chip-id` (8 hex) | device/owner; `UNIXNU_UNIQUE_CHIP_ID` | platform seed, in no repository; do not invent one |
| `--owner-trust-cache` | tool-generated from the IPSW caches plus the owner bundle | needs the kernel/IPSW pipeline |
| `--gpu-addon` | Adreno firmware from the OS/device | optional for a first boot |
| `--kernel-sdk`/`--kernel-tools` | kernel build | not in the IPSW |
