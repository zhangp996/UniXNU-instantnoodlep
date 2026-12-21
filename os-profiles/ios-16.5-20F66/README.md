# ios-16.5-20F66 profile (non-build-input snapshot)

> **Not a build input.** UniXNU resolves `--os ios-16.5-20F66` (and
> `[board] os_profile`) from `profiles/os/ios-16.5-20F66/profile.toml` in the
> UniXNU checkout. This directory is kept only as the IN2020 collection record:
> no build step, script or workflow reads it, and its values must not be used to
> reproduce an image. The authoritative profile is synced with the delivered build
> (8 GiB Data seed, prelink `slide = -0xdcc000`, the 29 explicit roots of the iOS 16.5
boot-critical list).

## Divergences from the authoritative profile

| Item | This snapshot | Authoritative `profiles/os/ios-16.5-20F66` |
| --- | --- | --- |
| `[payload.runtime] data_gib` | `100` (historical first-cut seed) | `8` (delivered seed) |
| `[kernel.prelink] kernel` | `TODO` | `build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/mach.development.bcm2837.unstripped` |
| `[kernel.prelink] slide` | `TODO` | `-0xdcc000` |
| `[kernel.prelink] roots` | `[]` | 29 explicit (16.5 list minus AMFI; the emitted closure keeps 30 components) |
| `[payload.runtime] data_seed_tool` | `scripts/make-data-seed.py` | runtime builder (`scripts/build-boot-runtime.py`) |
| `[payload] trust_cache_sha256` | 3 hashes | 2 hashes (static `df0f60fd…` and Cryptex1 `501fa23c…`); the 3-hash set is the one `board.toml [payload]` pins |
| `[payload.adt] root_match_volume_uuid` | `95b5ac16-…` | same in the profile file; `porting.toml` records `97a3eb1a-…` as the 20F66 OS volume: 「待核对」 |
| `kernel_args` | none (lives in `board.toml`) | `board.toml [payload]` |

## Source vs shipped kernel

- **Source:** `xnu-8796.121.2` (`c54f35ca767986246321eb901baf8f5ff7923f6a`), the
  `arch:patches/xnu-8796/series` patch set (52/52 apply cleanly).
- **Prelink target:** the shipped `kernelcache.release.iphone10b` is Darwin
  22.5.0, `root:xnu-8796.122.4~1/RELEASE_ARM64_T8015`; only its decompressed arm64
  slice is used, sha256
  `e6fa75598f47b5a9460a60913e2ac8e4cd6cd60eb475bb31da65b68ffbcfdad5`.

## Device and IPSW facts

- iPhone10,3 / d22ap, chip 0x8015, board 0x06, iOS 16.5 build 20F66.
- OS root volume UUID `95b5ac16-83b3-4a89-8368-6f44a0bd86d2` (SystemOS
  `556915a0-5005-4de5-b3e4-6b489dbb4c1a`).
- `[userdata]` first_lba 4133800, last_lba 30513146, lba_bytes 4096 (~100.6 GiB),
  so the volume can hold the delivered 8 GiB Data seed.

## History

This copy started as the profile that had no upstream `profiles/os` directory;
after the profile landed in UniXNU it was kept for the patch triage and payload
evidence. `PAYLOAD-INPUTS.md` and `PRELINK-RECORD.md` remain the review trail.
