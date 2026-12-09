# ios-16.5-20F66 patch triage

Official direction is confirmed by
`profiles/arch/arm64/patches/xnu-8796/series`: the kernel source is
**xnu-8796.121.2** (Darwin 22.5.0), the same version family as the shipped
`kernelcache.release.iphone10b` (8796.122.4), and the series is selected through
`[kernel] patch_series`.

## Measured on pristine trees

| Route | Source | Series | Total | Applied | Failed |
| --- | --- | --- | --- | --- | --- |
| A | xnu-8796.121.2 (`c54f35ca`) | `xnu-8796/series` | 52 | 52 | 0 |
| B | xnu-10063.141.1 (`d8b8029`) | `xnu/series` | 56 | 56 | 0 |

Both routes apply without manual edits. **A is chosen** because it matches the
iOS 16.5 kernelcache version family (a firmer prelink basis) and it is the
official series for this profile. The 8796.122.4 kernelcache is still the
prelink target; `[kernel.prelink] kernelcache_sha256` is its decompressed arm64
slice (`e6fa7559...`).

## Composition of `xnu-8796/series` (52 files)

- 44 main-series patches apply unchanged.
- 6 rebases in `xnu-8796/rebase/`: `apple-only-cpu-tunables`,
  `external-archive-dependencies`, `native-aes-personality`,
  `offline-owner-systemos-mount`, `source-machine-layer`,
  `zzx-pmap-sync-64bit-pa`.
- 2 toolchain extras: `extra/toolchain-clang-trivial-auto-var-init.patch`,
  `extra/clang24-compat.patch`.
- 3 dropped (the feature is absent in 8796): `pgz-aligned-validation`,
  `published-freezer-condition`, `public-entitlements-header`.
- 3 deferred (`kernel_exec.c` is 10063-shaped): `zzy-native-gpu-addon-mount`,
  `zzy-staged-system-apps`, `zzyb-native-cryptex-os-view`.

## Where it comes from

`xnu-8796/series` states it is derived from
`profiles/arch/arm64/patches/xnu/series` (the 10063 series used by
`ipados-17.7.11-21H461`), with the 10063 series left untouched; this one is for
XNU 8796 (iOS 16.5 / Darwin 22.5) and is selected by this profile.
