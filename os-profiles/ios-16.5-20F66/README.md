# ios-16.5-20F66 profile (first cut)

## Kernel facts (from `kernelcache.release.iphone10b`)

- Darwin **22.5.0**, `root:xnu-8796.122.4~1/RELEASE_ARM64_T8015`
- iOS **16.5**, build **20F66**, iPhone10,3 (d22ap), chip 0x8015, board 0x06

## Source pin vs shipped kernel

`apple-oss-distributions/xnu` publishes no `xnu-8796.122.4` tag (only 8796.101.5,
8796.121.2 and 8796.141.3), so the source pins `xnu-8796.121.2` at commit
`c54f35ca767986246321eb901baf8f5ff7923f6a`. The shipped kernel is one build ahead
of that tag (122.4 vs 121.2); the prelink and ABI audit must be checked against
the kernelcache, not assumed from the tag.

## arm64 patch series against 8796 (measured)

The shared `profiles/arch/arm64` series has **56** patches. Each was tested alone
against a pristine 8796.121.2 tree and then cumulatively:

- **44 apply cleanly.**
- **5 are newer-XNU-only and can be dropped:** `apple-only-cpu-tunables`
  (tunables), `pgz-aligned-validation`, `public-entitlements-header`,
  `published-freezer-condition`, `zzx-pmap-sync-64bit-pa` (SPTM pmap, which 8796
  does not have).
- **7 need rebasing; priority order:**
  1. `native-aes-personality` (`iokit/KernelConfigTables.cpp`) - required
  2. `offline-owner-systemos-mount` (`bsd/kern/kern_exec.c`) - required
  3. `external-archive-dependencies` (`makedefs/MakeInc.kernel`) - build deps
  4. `source-machine-layer` (`config/MASTER.arm64.bcm2837`) - build config
  5. `zzy-native-gpu-addon-mount` (`kern_exec.c`)
  6. `zzy-staged-system-apps` (`kern_exec.c`)
  7. `zzyb-native-cryptex-os-view` (`kern_exec.c`)

  5-7 gate optional features (GPU addon, staged apps, cryptex view) and can be
  deferred for a first boot.

**Minimal first-boot set:** the 44 clean patches plus rebase 1-4; defer 5-7.

## Status

`./unixnu defconfig`, `fetch` and `tree` pass; `build kernel` stops at the first
arch patch until the 7 are rebased. Profile TODO fields (prelink kernel/slide/
early_security_init/roots, ABI list, text fixups, ADT product-id, OS volume UUID)
are documented in `profile.toml` and still need the ABI-audit extraction.
