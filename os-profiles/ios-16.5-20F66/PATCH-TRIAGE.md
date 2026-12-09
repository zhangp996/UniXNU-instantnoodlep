# xnu-8796 / iOS 16.5 (20F66) kernel patch set

## Baseline

- Source: `apple-oss-distributions/xnu` tag `xnu-8796.121.2`, commit
  `c54f35ca767986246321eb901baf8f5ff7923f6a`.
- Shipped kernelcache: Darwin 22.5.0, `root:xnu-8796.122.4~1/RELEASE_ARM64_T8015`.
  Apple publishes no `8796.122.4` tag; the 122.4/121.2 delta is recorded, not guessed.
- Compared against the official arm64 series `profiles/arch/arm64/patches/xnu/series`
  (56 entries, written for xnu-10063.141.1). Git history has no iOS 16 / 8796 series;
  it was introduced by `73a793d` for the 10063 iPadOS profile.

The 8796 series is isolated in `profiles/arch/arm64/patches/xnu-8796/`; the 10063
series and patches are untouched. The iOS 16.5 profile selects it in profile.toml
`[kernel] patch_series` and in the board `[os_overrides."ios-16.5-20F66".kernel]`.

## Composition: 54 entries = 44 unchanged + 6 rebased + 4 8796-only

| # | patch | source | 10063 -> 8796 | role |
| --- | --- | --- | --- | --- |
| 1 | `toolchain-clang-trivial-auto-var-init` | arch series | 8796 专用新增 | 保留/诊断 |
| 2 | `clang24-compat` | arch series | 8796 专用新增 | 保留/诊断 |
| 3 | `kpc-from-10063` | arch series | 8796 专用新增 | 保留/诊断 |
| 4 | `arm64-platform-sleep-hook` | arch series | 8796 专用新增 | 保留/诊断 |
| 5 | `apple-only-cpu-tunables` | arch series | 改写（8796 版） | 保留/诊断 |
| 6 | `architectural-timer-entry` | arch series | 保持（直接应用） | 启动相关 |
| 7 | `armvirt-platform-personality` | arch series | 保持（直接应用） | 启动相关 |
| 8 | `cxx-flag-dependencies` | arch series | 保持（直接应用） | 启动相关 |
| 9 | `disabled-deferred-reclaim` | arch series | 保持（直接应用） | 保留/诊断 |
| 10 | `external-archive-dependencies` | arch series | 改写（8796 版） | 保留/诊断 |
| 11 | `kernel-sdk-root` | arch series | 保持（直接应用） | 启动相关 |
| 12 | `local-availability` | arch series | 保持（直接应用） | 启动相关 |
| 13 | `mockfs-intermediate-lookup` | arch series | 保持（直接应用） | 启动相关 |
| 14 | `mockfs-memory-device-width` | arch series | 保持（直接应用） | 保留/诊断 |
| 15 | `mockfs-statfs` | arch series | 保持（直接应用） | 启动相关 |
| 16 | `mockfs-test-file` | arch series | 保持（直接应用） | 保留/诊断 |
| 17 | `mockfs-typed-allocation` | arch series | 保持（直接应用） | 启动相关 |
| 18 | `native-4k-bootstrap-capacity` | arch series | 保持（直接应用） | 启动相关 |
| 19 | `native-4k-signature-hash-cache` | arch series | 保持（直接应用） | 启动相关 |
| 20 | `native-4k-user-abi` | arch series | 保持（直接应用） | 启动相关 |
| 21 | `native-aes-personality` | arch series | 改写（8796 版） | 保留/诊断 |
| 22 | `native-arm-pan` | arch series | 保持（直接应用） | 保留/诊断 |
| 23 | `native-dt-panic-region` | arch series | 保持（直接应用） | 保留/诊断 |
| 24 | `native-lookup-trace` | arch series | 保持（直接应用） | 保留/诊断 |
| 25 | `native-priv-work-interval` | arch series | 保持（直接应用） | 保留/诊断 |
| 26 | `native-quiet-managed-page-report` | arch series | 保持（直接应用） | 保留/诊断 |
| 27 | `native-text-fixup` | arch series | 保持（直接应用） | 启动相关 |
| 28 | `native-trust-cache-runtime` | arch series | 保持（直接应用） | 启动相关 |
| 29 | `native-union-getattrlistbulk` | arch series | 保持（直接应用） | 保留/诊断 |
| 30 | `native-union-lower-directory` | arch series | 保持（直接应用） | 保留/诊断 |
| 31 | `native-work-interval-soft-fail` | arch series | 保持（直接应用） | 保留/诊断 |
| 32 | `native-work-interval-trace` | arch series | 保持（直接应用） | 保留/诊断 |
| 33 | `native-work-interval-instance` | arch series | 保持（直接应用） | 保留/诊断 |
| 34 | `non-apple-cache-monitor` | arch series | 保持（直接应用） | 启动相关 |
| 35 | `non-apple-iommu-bootstrap` | arch series | 保持（直接应用） | 启动相关 |
| 36 | `non-apple-pmap-field` | arch series | 保持（直接应用） | 启动相关 |
| 37 | `null-root-media` | arch series | 保持（直接应用） | 启动相关 |
| 38 | `offline-component-load-probes` | arch series | 保持（直接应用） | 启动相关 |
| 39 | `offline-legacy-start` | arch series | 保持（直接应用） | 启动相关 |
| 40 | `offline-native-gpu-broker` | arch series | 保持（直接应用） | 保留/诊断 |
| 41 | `offline-owner-boot-manifest` | arch series | 保持（直接应用） | 启动相关 |
| 42 | `offline-owner-cache-carrier` | arch series | 保持（直接应用） | 启动相关 |
| 43 | `offline-owner-root-binding-audit` | arch series | 保持（直接应用） | 启动相关 |
| 44 | `offline-owner-root-crypto-probe` | arch series | 保持（直接应用） | 启动相关 |
| 45 | `offline-owner-systemos-mount` | arch series | 改写（8796 版） | 保留/诊断 |
| 46 | `offline-owner-z-air-init` | arch series | 保持（直接应用） | 启动相关 |
| 47 | `offline-pgz-alignment-probe` | arch series | 保持（直接应用） | 保留/诊断 |
| 48 | `source-corecrypto14-bootstrap` | arch series | 保持（直接应用） | 启动相关 |
| 49 | `source-machine-layer` | arch series | 改写（8796 版） | 保留/诊断 |
| 50 | `source-pthread-bootstrap` | arch series | 保持（直接应用） | 启动相关 |
| 51 | `zzw-native-adreno-sandbox-grant` | arch series | 保持（直接应用） | 保留/诊断 |
| 52 | `zzwb-native-sandbox-grant-set-properties` | arch series | 保持（直接应用） | 保留/诊断 |
| 53 | `zzx-pmap-sync-64bit-pa` | arch series | 改写（8796 版） | 保留/诊断 |
| 54 | `zzyc-owner-skip-launch-constraints` | arch series | 保持（直接应用） | 保留/诊断 |

## Rebased for 8796 (6)

### `apple-only-cpu-tunables`

`profiles/arch/arm64/patches/xnu-8796/rebase/apple-only-cpu-tunables.patch`, from the 10063 patch
of the same name.

- 8796 的 start.s 无条件 include <arm64/tunables/tunables.s> 并调用 APPLY_TUNABLES，但 tag 不含 osfmk/arm64/tunables/，BCM2837 下 APPLE_ARM64_ARCH_FAMILY 未定义，必须用 #if 包住；8796 多一行 #include "assym.s"，只需对齐上下文。

### `external-archive-dependencies`

`profiles/arch/arm64/patches/xnu-8796/rebase/external-archive-dependencies.patch`, from the 10063 patch
of the same name.

- UniXNU 两遍构建依赖外部 archive 触发重链接；8796 没有 .unstripped.noctf 规则，依赖改挂到 $(KERNEL_FILE_NAME).unstripped。

### `native-aes-personality`

`profiles/arch/arm64/patches/xnu-8796/rebase/native-aes-personality.patch`, from the 10063 patch
of the same name.

- CONFIG_XNU_NATIVE_AES=y 需要注册 NativeAES personality；8796 的 iokit/KernelConfigTables.cpp 只有 42 行，锚点换成文件末尾的 ")";。

### `offline-owner-systemos-mount`

`profiles/arch/arm64/patches/xnu-8796/rebase/offline-owner-systemos-mount.patch`, from the 10063 patch
of the same name.

- 8796 的 kern_exec.c 没有 10063 那行 CodeSignature->CoreEntitlements include 切换，只丢弃该 hunk；其余 hunk 在累计补丁树上按 8796 行号重新生成。

### `source-machine-layer`

`profiles/arch/arm64/patches/xnu-8796/rebase/source-machine-layer.patch`, from the 10063 patch
of the same name.

- 8796 的 files.arm64 引用 amcc_rorgn_ppl.c 与 amcc_rorgn_common.c，但 tag 里只有 amcc_rorgn.h；加 CONFIG_APPLE_AMCC + apple_amcc 守卫跳过。

### `zzx-pmap-sync-64bit-pa`

`profiles/arch/arm64/patches/xnu-8796/rebase/zzx-pmap-sync-64bit-pa.patch`, from the 10063 patch
of the same name.

- 8796 无 osfmk/arm64/sptm/，但 osfmk/arm/pmap/pmap.c 有同一函数；SM8250 8GiB DRAM 跨 4GiB，pp << PAGE_SHIFT 会截断，改用 ptoa()，只保留 arm/pmap hunk。

## 8796-only additions (4)

### `toolchain-clang-trivial-auto-var-init`

`profiles/arch/arm64/patches/xnu-8796/extra/toolchain-clang-trivial-auto-var-init.patch`.

- 8796 的 CFLAGS_GEN 带 Apple clang 专用的 -enable-trivial-auto-var-init-zero-knowing-it-will-be-removed-from-clang，Linux clang 24 直接拒绝；删掉该 flag，保留 -ftrivial-auto-var-init=zero。

### `clang24-compat`

`profiles/arch/arm64/patches/xnu-8796/extra/clang24-compat.patch`.

- 让 8796 源码适配 clang 24 / bounds-safety 与 UniXNU 的 Linux 构建：os_get_pointee_type + KALLOC_TYPE_IS_COMPATIBLE_PTR 不再解引用 void*；UIO_STACKBUF 取代被 clang 拒绝的超对齐 char 数组（36 处）；IORPC 增加 kernel-only kernelContent 字段（新 iig 生成）；编译规则加 -MJ $(@:o=o.json)（UniXNU archive 构建读取 compile recipe）；pthread shims 补 proc_get_jit_entitled 回调（10063 libpthread feed 需要）。

### `kpc-from-10063`

`profiles/arch/arm64/patches/xnu-8796/extra/kpc-from-10063.patch`.

- Apple 公开的 8792/8796/10002 tag 全部缺少 osfmk/arm64/kpc.c，而 files.arm64 仍引用它；从 10063 取回（含 Apple 自带 non-Apple arm64 fallback），BCM2837 走 fallback，只去掉 8796 没有的 <kern/cpc.h> include。

### `arm64-platform-sleep-hook`

`profiles/arch/arm64/patches/xnu-8796/extra/arm64-platform-sleep-hook.patch`.

- UniXNU ArmCpu 驱动把 arm64_platform_sleep_hook 声明为 weak_import 并条件赋值；Linux clang 把它发成强未定义引用，内核里补一个 NULL 定义即可链接；platform-sleep 默认关闭（还需 boot arg 与 PSCI conduit）。

## Dropped (3) - the feature does not exist in xnu-8796.121.2

- `pgz-aligned-validation`: 目标函数 zone_id_require_aligned 在 8796 全树不存在（post-8796 新增）。
- `published-freezer-condition`: 8796 全树无 FREEZE_ENABLED_DEFAULT（post-8796 新增）。
- `public-entitlements-header`: 8796 的 necp_client.c 没有 CodeSignature->CoreEntitlements include 切换；4 个 web-browser entitlement 常量只服务新浏览器特性。

## Deferred (3) - optional, needs a kernel_exec.c rebase on 8796

- `zzy-native-gpu-addon-mount`: 可选 GPU addon 只读 union；kern_exec.c 大块插入按 10063 布局。
- `zzy-staged-system-apps`: 可选 staged system apps；依赖 GPU addon 补丁。
- `zzyb-native-cryptex-os-view`: 可选 cryptex OS 视图；kern_exec.c 大块插入按 10063 布局。

## Tag omissions found while building

Apple's published 8792/8796/10002 trees omit `osfmk/arm64/kpc.c`, `mcount.s`,
`hibernate_asm.s`, `hi_res_clock_map.c` and the AMCC `.c` files, although
`osfmk/conf/files.arm64` references them. This config selects only `kpc.c`,
restored from 10063 (its own non-Apple arm64 fallback compiles for BCM2837);
the AMCC files are skipped with `apple_amcc`, and the other three are not selected.

## Build

- Command: `./unixnu build kernel --skip-prelink` (from UniXNU, Linux/WSL toolchain).
- Output: `out/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.macho`
  (17,494,784 bytes, Mach-O 64-bit arm64 `MH_EXECUTE`,
  sha256 `b167c5c88c81c290990319eeb88d3c6031f000d59bc63212453d33935b8c806c`).
- Version string: `Darwin Kernel Version 22.5.0 ... root:ios-obj/DEVELOPMENT_ARM64_BCM2837`.
- Logs: `out/instantnoodlep/ios-16.5-20F66/instantnoodlep/logs/kernel.log` and
  `kernel-bootstrap.log`, plus the per-archive logs in the same directory.

### Prelink gap (not faked)

`[kernel.prelink]` still needs `slide`, `early_security_init` and `roots` from the
8796 kernelcache; they are left as TODO. The native kernel is staged with
`--skip-prelink`, and `kernel.json` records `prelink_skipped: true`,
`kernelcache_kexts_added: false`, `boot_verified: false`.

