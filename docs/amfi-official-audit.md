# AMFI 官方规定审计与去除诊断开关的最小修复路径

> **只读审计（2026-12-13）**：本轮只读仓库、源码树、补丁与官方文档，不修改代码；除按协调者
> 指令产出 ufs142 外不做构建。审计对象为 `/opt/in2020/ufs52b-dev`（设备仓库）与
> `/opt/UniXNU`（2026-12-13 的构建树）。行号以本文写作时的文件为准。

## 0. 结论摘要

- **AMFI 是原版 Apple 组件**，`"AMFI: No PMGR?"` 与 `ConfigurationSettings.cpp:152` 不是我们
  的补丁产生的；我们只在诊断构建里用 `scripts/patch-amfi-skip-init.py` 跳过它。
- 当前镜像同时依赖三处诊断绕过，但性质不同：
  1. `amfi_get_out_of_my_way=1`：官方文档明确“只用于诊断启动，它会改变安全策略”
     （`docs/zh/xnu/boot-arguments.md:47,51`）。
  2. `kona-skip-ignition=1`：**本仓库自造**（`patches/xnu/zzz-ufs48-ignition-owner.patch:8-25`），
     只把 pid1 对 `security.mac.img4.ignition_blob` 的 sysctl 查询短路成 `ENOENT`。
     **它与 AMFI 的 PMGR 检查无关**，不是 “No PMGR” 的依赖；删除它不会修复 panic，
     保留它也不会造成 panic。
  3. `scripts/patch-amfi-skip-init.py`：对原版 AMFI ConfigurationSettings 初始化的一字补丁
     （VA `0xFFFFFFF004935914`，`0x9400634B` → `0x17FFFFD6`），是 “No PMGR” panic 的
     直接绕过。ufs142 才把它接进构建。
- **ufs142 实机（2026-12-13）**：接入该一字补丁后 panic=0、44 个 boot task（到
  `launchd_cache_loader`）、`cpus=8 avail=8 run=7`、backboardd(pid=55) 在 t=120 仍存活。
  这证明诊断旁路在实机成立，但 AMFI 初始化是被**跳过**而不是满足，官方 PMGR 集成仍是
  唯一正式的替代（详见 `docs/boot-ufs142.md`）。
- 官方替代是 **`XNU_SHENG_PMGR` + ShengPlatformPower 发布 `ApplePMGRNub`**；设备仓库
  `board.toml`/`configs/`/`patches/` 里对 `SHENG_PMGR`/`sheng-platform-power` 的引用为
  **0 处**，本树也没有 SM8250 的 provider 源码/构建脚本（需移植 `ShengPlatformPower.cpp`
  与 `build-*-platform-power.py`）。
- `patches/xnu/sheng-platform-power.patch` **适用于 8796/iOS 16**：在本构建树的
  `tree/.cache/xnu-work` 上 `git apply --check` 返回 0（上下文是通用 `bsd_init.c`）。
- `[kernel.prelink] early_security_init` 官方支持，但本 profile 刻意未启用（`profile.toml:64-66`：
  AMFI kext 0 符号、kmod start 签名不匹配，属逆向任务）。它本身也会运行 AMFI 初始化，
  所以应在 PMGR nub 之后启用，而不是先启用。

## 1. 逐项核查：官方要求的输入我们有/没有

| 官方输入 | 状态 | 位置 / 证据 |
| --- | --- | --- |
| `XNU_SHENG_PMGR`（PMGR 集成） | **无（0 处）** | `board.toml`、`configs/*`、`patches/*` 均无 `SHENG_PMGR`/`sheng-platform-power`；defconfig 也没有 `CONFIG_XNU_SHENG_PMGR`。官方构建支持存在：`scripts/build-xnu-4k-baseline.sh:397-411`（校验并传入 `-DXNU_SHENG_PMGR`）、`:877-882`（force-load `build/sheng-platform-power/libShengPlatformPower.a`）。补丁本体 `patches/xnu/sheng-platform-power.patch` 存在且可应用于 8796。 |
| `[kernel.prelink] early_security_init` | **无（刻意不启用）** | 构建实际使用的 `profiles/os/ios-16.5-20F66/profile.toml:64-66` 写明 “intentionally unset”；设备仓库快照 `os-profiles/…/profile.toml:55` 是 `"TODO"`（非构建输入）。工具支持完整：`kits/XnuPrelink/emit_prelink.py:117,137-156,255-258`，CLI `--early-security-init BUNDLE=ORIGINAL_VA` 在 `:316`。 |
| `/chosen/amfi-only-platform-code` | **有 = 0** | `board.toml:307`（`[os_overrides."ios-16.5-20F66".adt.chosen.u32]`）。profile 的值同为 0，并注明 “keeps AMFI in the platform code policy”（`profiles/os/ios-16.5-20F66/profile.toml:176,183`；`REFERENCE-ADOPTION.md:657,679`）。符合 `docs/zh/concepts/security.md:38`“让 AMFI 保持在平台代码策略”。 |
| `XNU_VERIFIED_ROOT_PROBE` | **无（默认 0）** | `configs/instantnoodlep_defconfig` 未设置（只有第 51、61 行的 OWNER_ROOT 两项）；`scripts/build-xnu-4k-baseline.sh:323` 默认 0。`kits/VerifiedRoot` 存在（README/`verified_root.c`/`manifest.py`），但设备 UFS 路径用的是 `drivers/KonaUfs/UfsVrStub.c` 的 no-op 桩，不是真实策略包。 |
| `XNU_OWNER_ROOT_AUDIT` | **有 = 1** | `configs/instantnoodlep_defconfig:61`；`bsd_init.c:1467,1646`。 |
| `XNU_OWNER_ROOT_TRUST` | **有 = 1** | `configs/instantnoodlep_defconfig:51`；`bsd_init.c:1484,1512,1647`。 |
| `XNU_SOURCE_CORECRYPTO14`（SHENG_PMGR 前置） | **有 = y** | `configs/instantnoodlep_defconfig:3`；`build-xnu-4k-baseline.sh:402-405` 要求它为 1。 |
| `pmgr=2`（板级 PMGR 集成开关） | **有** | 正式集 `board.toml:167`；payload 守卫 `scripts/unixnu/payload.py:172-189`（`native-ufs-root=1` 需要恰好一个 `pmgr=2` 且内核导出 `_sheng_pmgr_run`）。 |
| 预链接 roots 里的 `com.apple.driver.ApplePMGR` | **有，但不够** | `board.toml:273`、真实 profile `profiles/os/ios-16.5-20F66/profile.toml:100`。它是 kext，不是平台代码在 AMFI 之前发布的 `ApplePMGRNub`；预链接它不能替代 PMGR 集成（ufs138–ufs141 实机已证明）。 |

## 2. `"AMFI: No PMGR?" @<fffffff0040619c4>:152` 来自哪里

**来源：原版 Apple `com.apple.driver.AppleMobileFileIntegrity`（kernelcache 8796.122.4），
不是我们自造。** 证据：

- 原始 `kernelcache.decompressed` 偏移 `10312764` 处有 `No PMGR` 字符串；预链接闭包
  `kernel/kernel.json` 的 components 同时含 `com.apple.driver.AppleMobileFileIntegrity`
  与 `com.apple.driver.ApplePMGR`。
- panic 调用的精确参数（`REFERENCE-ADOPTION.md:1114-1118`）：
  `0xFFFFFFF00494E678: bl #3792`（fatal helper），`fmt=0x4061C35`（`"AMFI: No PMGR?\n" @%s:%d`）、
  `file=0x40619C4`（`ConfigurationSettings.cpp`）、`line=0x98`（152）；panic 帧
  `0x494E67C/0x4935918/0x49356FC` 与此吻合。
- 执行路径是 AMFI 的 ConfigurationSettings 初始化：函数体在 `0x4935730`，冷尾在
  `0x4935914: bl 0x494E640`；kmod-start trampoline 不在该路径上
  （`scripts/patch-amfi-skip-init.py:1-40` 的验证注释）。
- 我们唯一改动它的是诊断补丁：`scripts/patch-amfi-skip-init.py` 把 `0x4935914` 的 BL 改到
  同函数 epilogue `0x493586C`（`0x17FFFFD6`）。ufs142 才接入构建。

**为什么需要 PMGR：** AMFI 的 `OSBundleLibraries` 含 `com.apple.driver.ApplePMGR`
（`REFERENCE-ADOPTION.md:1076-1078`）。ConfigurationSettings 初始化要找一个
`ApplePMGRNub` 平台 provider，通过它读取一个安全模式值、置 bit 2 再写回；没有 provider 时
AMFI 会等待（设备记录给出 30 s）然后 panic。设备记录给出了 nub 契约：
`nub+0x88` 的 slot 320/321、ApplePMGR 自身实现返回 `0xffffffff` 且不做硬件操作
（`docs/.vitepress/device-records/fuxi-xrc111.toml:219`）。

**时序：** 官方位置是 `bsd_init` 在 `bsd_bufferinit()` 之后、日历初始化之前调用
`sheng_pmgr_run()`（`patches/xnu/sheng-platform-power.patch:8-12`；
`docs/zh/xnu/patch-reference.md:61`）。fuxi/marble 的设备记录表明，在此时发布
`ApplePMGRNub` 后 AMFI 不再 panic（`device-records/marble-milacy.toml:182`、
`fuxi-xrc111.toml:217-219`）。仅把 `ApplePMGR` kext 放进预链接 roots 不够：
ufs138–ufs141 实机在同一份 roots 下仍然 panic。

**判定：官方已有组件 + 我们缺失 PMGR 集成；不是“我们自造的 panic”。**

## 3. 去掉 `amfi_get_out_of_my_way` / `kona-skip-ignition` 的最小修复路径

### 第 1 步（核心，优先）：启用官方 PMGR 集成，让 AMFI 的 PMGR 检查自然通过

1. **移植 SM8250 ShengPlatformPower provider**（本树没有）：
   - 参考 UniXNU-sheng 的 `package/ShengPlatformPower.cpp`（commit `08cde20`，见
     `docs/porting/power.md:243` 与 fuxi 记录）与 `scripts/build-fuxi-platform-power.py`。
   - 产物固定为 `build/sheng-platform-power/libShengPlatformPower.a`，导出
     `sheng_pmgr_run()`，按 audited ABI 发布 `ApplePMGRNub`：`nub+0x88` slot 320/321；
     AMFI 读/OR bit2/写回；provider 返回 `0xffffffff`、不得触碰真实电源硬件
     （它是 AMFI 桥，不是电源管理）。
2. **把 `sheng-platform-power.patch` 放进设备序列**：`patches/xnu/sheng-platform-power.patch`
   （本树 `git apply --check` 于 8796 树返回 0）。注意设备现有
   `zzz-boot-progress.patch` 里的 `sheng_pmgr_run` 只是官方补丁的上下文，当前 111 条已应用
   补丁中没有该调用（`tree/.cache/xnu-work/bsd/kern/bsd_init.c` 无 `sheng_pmgr_run`）。
3. **`configs/instantnoodlep_defconfig` 加 `CONFIG_XNU_SHENG_PMGR=1`**（`SOURCE_CORECRYPTO14`
   已经是 y），构建脚本会 force-load provider archive；`pmgr=2` 保持。
4. **删除 `drivers/KonaUfs/UfsVrStub.c:56-63` 的 weak `sheng_pmgr_run()` 空桩**：它只为让
   payload 守卫的符号检查通过（注释自称 “only satisfies packaging”），真实 provider 接入后
   会与 weak 桩混淆（weak 会被 strong 覆盖，但保留它会让守卫继续误判）。
5. **去掉构建期 `patch-amfi-skip-init.py` 调用**（可保留为 `UNIXNU_DIAGNOSTIC_AMFI=1`
   下的可选诊断），并删除 `amfi_get_out_of_my_way=1`。
6. **删除 `kona-skip-ignition=1`**：它与 PMGR 无关（见 §0），只在 `zzz-ufs48` 里短路 pid1 的
   ignition-blob sysctl；PMGR 修复后再评估 ignition 路径是否需要保留该诊断。
7. **验证**：`llvm-nm --defined-only kernel.macho` 有强符号 `_sheng_pmgr_run`；
   `scripts/audit-amfi-pmgr-contract.py` 通过；payload 守卫由真实 provider 满足；
   实机日志无 `AMFI: No PMGR?`。
8. **风险**：
   - SM8250 的 PMGR/AVS 语义与电源域时序；该 bridge 只满足 AMFI 契约，不做真实电源管理。
   - AMFI 对 nub 的 personality/ABI 匹配，provider 表必须绑定本 kernelcache 的地址。
   - 失败时 AMFI 可能在更后面（policy/keystore）崩溃，必须先跑契约审计脚本再上机。

### 第 2 步（root，替代 `kona-allow-unverified` / `kona-cs-attach-nocheck`）

- 用 `kits/VerifiedRoot` 的 `tools/manifest.py` 生成签名策略包，构建
  `build/verified-root-xnu/libVerifiedRootProbe.a`，`--verified-root-bundle` 选择策略；
- `configs/instantnoodlep_defconfig` 加 `CONFIG_XNU_VERIFIED_ROOT_PROBE=1`；
- 用真实 `kits/VerifiedRoot/src/verified_root.c` + `adapters/xnu_crypto.c` 替换
  `drivers/KonaUfs/UfsVrStub.c` 的 `vr_open/vr_open_header/vr_verify_block` no-op 桩；
- 保留 `XNU_OWNER_ROOT_AUDIT`/`XNU_OWNER_ROOT_TRUST`，删除 `zzz-rootauth-bypass`、
  `kona-allow-unverified=1` 与 `kona-cs-attach-nocheck=1`；
- 风险：策略包大小（fuxi 记录 ~70 MB 内嵌哈希）、签名链与 `root_match_volume_uuid` 绑定。

### 第 3 步（可选）：`early_security_init`

- 官方语义是 `[kernel.prelink] early_security_init` 在指定地址运行原版 AMFI 初始化器
  （`docs/zh/concepts/security.md:38`）。工具已支持
  `--early-security-init com.apple.driver.AppleMobileFileIntegrity=<VA>`
  （`kits/XnuPrelink/emit_prelink.py:316`）。
- 但 AMFI kext 无符号、kmod-start 签名是 `(kmod_info*, void*)`，定位初始化器是逆向任务
  （`profiles/os/ios-16.5-20F66/profile.toml:64-66`）。它本身会执行 AMFI 的 PMGR 检查，
  因此**必须在 PMGR nub 可用之后**再启用；否则只是把 panic 提前。
- 风险：地址随 kernelcache 变化；prelink key 需包含它；需要与 `patch-amfi-skip-init.py` 互斥。

### 3.1 XNU_SHENG_PMGR 落地清单（建议 ufs143 配方）

按最小改动顺序（每步都可独立验证）：

1. **Provider 源码**：新增 `drivers/ShengPlatformPower/ShengPlatformPower.cpp`（或 `package/`），
   按 UniXNU-sheng `08cde20` 的 audited ABI 发布 `ApplePMGRNub`：provider 表在 `nub+0x88`
   的 slot 320/321；AMFI 读/OR bit2/写回；provider 返回 `0xffffffff`，不触碰真实电源硬件；
   读取当前参数名 `pmgr`（不是旧名 `sheng-pmgr`）。
2. **构建脚本**：新增 `scripts/build-platform-power.py`，输出固定路径
   `build/sheng-platform-power/libShengPlatformPower.a`；在 `board.toml [kernel] archives`
   列表加该脚本（与 `build-ufs-vr-stub.py` 同一模式）。
3. **配置**：`configs/instantnoodlep_defconfig` 加 `CONFIG_XNU_SHENG_PMGR=1`
   （`CONFIG_XNU_SOURCE_CORECRYPTO14=y` 已具备）；`pmgr=2` 保留。
4. **补丁**：把 `patches/xnu/sheng-platform-power.patch` 加入 `patches/xnu/series`
   （8796 `git apply --check` 已过）；放在 `zzz-*` 之前，避免与 `zzz-boot-progress` 的
   `bsd_init.c` 上下文冲突。
5. **去桩**：删除 `drivers/KonaUfs/UfsVrStub.c:56-63` 的 weak `sheng_pmgr_run()`
   （保留会让 payload 守卫继续误判）。
6. **去诊断**：删除构建期 `patch-amfi-skip-init.py` 调用与 `amfi_get_out_of_my_way=1`、
   `kona-skip-ignition=1`（前者是安全策略开关，后者与 PMGR 无关）。
7. **离线验证**：`llvm-nm --defined-only kernel.macho | grep _sheng_pmgr_run` 为强符号；
   `python3 scripts/audit-amfi-pmgr-contract.py --candidate <prelinked>` 通过；
   `scripts/unixnu/payload.py check_native_root` 通过。
8. **上机判据**：与 ufs142 相同（panic=0、boot task、`cpus=8 avail=8 run=7`、用户态），
   并额外确认 `AMFI: No PMGR?` 的消失来自 PMGR provider 而不是补丁；日志应出现 PMGR/nub
   相关检查点。
9. **回滚**：保留 ufs142 镜像；若 AMFI 在后续 policy/keystore 阶段崩溃，回到诊断镜像并先跑
   契约审计定位，不叠加开关。

风险：provider 是 AMFI 桥而非电源管理；provider 表地址绑定本 kernelcache 的
`ApplePMGRNub` 布局；SM8250 的 PMGR/AVS 语义与电源域时序未验证。

### 需要的输入清单

| 输入 | 现在 | 需要做什么 |
| --- | --- | --- |
| `CONFIG_XNU_SHENG_PMGR=1` | 无 | defconfig 加一行 |
| `sheng-platform-power.patch` | 有（未挂载） | 加入 `patches/xnu/series`（8796 可应用） |
| SM8250 ShengPlatformPower provider + 构建脚本 | 无 | 从 UniXNU-sheng/fuxi 移植，输出 `build/sheng-platform-power/libShengPlatformPower.a` |
| `pmgr=2` | 有 | 保留 |
| `early_security_init` | 无（刻意） | PMGR 后逆向 AMFI 入口，填 VA |
| VerifiedRoot 策略包 + `XNU_VERIFIED_ROOT_PROBE=1` | 无 | 生成签名 bundle，替换 UFS no-op 桩 |
| `amfi_get_out_of_my_way` / `kona-skip-ignition` / AMFI 一字补丁 | 使用中 | 随 PMGR/root 落地删除 |

## 4. 三栏结论

| 类别 | 项目 |
| --- | --- |
| **官方已有但未启用** | `XNU_SHENG_PMGR`（build 支持 + `sheng-platform-power.patch` + provider 链接路径）；`[kernel.prelink] early_security_init`；`XNU_VERIFIED_ROOT_PROBE` + `kits/VerifiedRoot`；`/chosen/amfi-only-platform-code`（已启用，值 0 正确）；`pmgr=2`（已启用）。 |
| **官方没有、需自研/移植** | SM8250 的 `ShengPlatformPower` provider 源码与 `build-*-platform-power.py`（本树只有 fuxi/marble/UniXNU-sheng 记录，无源码）；AMFI early-init 的 VA 发现（AMFI 0 符号，需逆向）；SM8250 PMGR/AVS 时序与 provider 表 ABI 绑定。 |
| **我们自造、需替换/删除** | `scripts/patch-amfi-skip-init.py`（AMFI 初始化一字补丁，诊断）；`drivers/KonaUfs/UfsVrStub.c` 的 `_sheng_pmgr_run` 与 `vr_*` no-op 桩；`zzz-rootauth-bypass.patch` / `zzz-owner-bringup-stubs.patch`；`kona-skip-ignition` 诊断补丁；`amfi_get_out_of_my_way=1`、`kona-allow-unverified=1`、`kona-cs-attach-nocheck=1`、`cs_debug=1`。 |

## 5. 为什么“从未启用”官方路线

- 设备仓库对 `SHENG_PMGR`/`sheng-platform-power` 的引用为 0：`board.toml` 只把
  `com.apple.driver.ApplePMGR` 放进预链接 roots（`board.toml:273`），`configs/` 无
  `CONFIG_XNU_SHENG_PMGR`，`patches/` 未挂载 `sheng-platform-power.patch`。
- 记录中的理由是“本树没有 SHENG_PMGR/platform-power archive，需要为 SM8250 实现/移植”
  （`REFERENCE-ADOPTION.md:1079-1082`），而 profile 注释假设“预链接的 PMGR nub 会满足
  No PMGR 分支”（`profiles/os/ios-16.5-20F66/profile.toml:83-84`）。实机 ufs138–ufs141
  证明该假设不成立：预链接 kext 不等于在 AMFI 之前发布的 `ApplePMGRNub`。
- 作为替代，构建里加了 `UfsVrStub.c` 的 weak `sheng_pmgr_run` 空桩，仅用于通过 payload
  守卫（`UfsVrStub.c:56-63`，注释 “This is NOT an implementation of the AMFI PMGR
  contract; it only satisfies packaging.”），再加 `patch-amfi-skip-init.py`/`amfi_get_out_of_my_way`
  绕过 panic。这条路线能启动，但不满足官方 AMFI/PMGR 契约。

## 6. 证据清单（文件:行）

| 证据 | 位置 |
| --- | --- |
| 官方 AMFI 策略与输入 | `docs/zh/concepts/security.md:3,9-14,36-38` |
| `amfi_get_out_of_my_way` 仅诊断 | `docs/zh/xnu/boot-arguments.md:47,51` |
| `pmgr=<n>` 板级 PMGR 集成 | `docs/zh/xnu/boot-arguments.md:58` |
| `sheng-platform-power` 在日历初始化前运行 | `docs/zh/xnu/patch-reference.md:61` |
| PMGR 调用点 | `patches/xnu/sheng-platform-power.patch:8-12` |
| 构建开关与 provider 链接 | `scripts/build-xnu-4k-baseline.sh:397-411,877-882` |
| AMFI/PMGR 契约审计脚本 | `scripts/audit-amfi-pmgr-contract.py:1-40` |
| early_security_init 工具支持 | `kits/XnuPrelink/emit_prelink.py:117,137-156,255-258,316` |
| early_security_init 刻意未启用 | `profiles/os/ios-16.5-20F66/profile.toml:64-66` |
| AMFI 预链接假设不成立 | `profiles/os/ios-16.5-20F66/profile.toml:83-84`；`REFERENCE-ADOPTION.md:1076-1082` |
| panic 调用参数与帧 | `REFERENCE-ADOPTION.md:1114-1118,1150-1153` |
| nub 契约（slot 320/321、OR bit2） | `docs/.vitepress/device-records/fuxi-xrc111.toml:219` |
| 30 s 等待与官方修法 | `docs/.vitepress/device-records/nx769j-xwsjjctz.toml:394` |
| 预链接 PMGR 桥的成功案例 | `docs/.vitepress/device-records/marble-milacy.toml:182`、`fuxi-xrc111.toml:217` |
| 设备无 SHENG_PMGR | `board.toml`（无匹配）、`configs/instantnoodlep_defconfig:3,51,61`、`patches/`（无匹配） |
| `amfi-only-platform-code=0` | `board.toml:307`、`profiles/os/ios-16.5-20F66/profile.toml:176,183`、`REFERENCE-ADOPTION.md:657,679` |
| 源码 UFS no-op 桩 | `drivers/KonaUfs/UfsVrStub.c:19-63` |
| `kona-skip-ignition` 真实语义 | `patches/xnu/zzz-ufs48-ignition-owner.patch:8-25` |
| payload PMGR 守卫 | `scripts/unixnu/payload.py:172-189` |
