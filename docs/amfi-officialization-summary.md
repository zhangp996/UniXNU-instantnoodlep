# AMFI 官方化终审汇总：ufs143 失败点 → ufs144 成功

> 提交对象：合规审查终审（rectification item 18/E3）。
> 范围：把 AMFI 从“诊断旁路”切换到“原版 AMFI + 官方 `XNU_SHENG_PMGR` 的
> `ApplePMGRNub`”，并如实登记仍未实现的功能（Image4 ignition）。
> 依据：`docs/amfi-official-audit.md`、`docs/boot-ufs143.md`、
> `docs/boot-ufs144.md`、`porting.toml` [diagnostics] 与实机日志。

## 0. 终审结论

1. **AMFI = 原版 + PMGRNub（官方 `XNU_SHENG_PMGR`）已达成，并已实机验证**：
   ufs144（md5 `de782b6cc6d60a45d19e3a30d817b860`）panic=0、boot task=44（到
   `launchd_cache_loader`）、`cpus=8 avail=8 run=7`、PMGRNub 生效、AMFI 无
   `"No PMGR?"`，且**没有** `patch-amfi-skip-init` 一字补丁、**没有**
   `amfi_get_out_of_my_way=1`。
2. 剩余诊断开关全部是**已知功能缺失**的临时旁路，已逐项登记删除条件；其中
   Image4 ignition 是 ufs143 的唯一失败点（`boottask=0`），已用登记过的
   `kona-skip-ignition=1` 处理，不是 AMFI/PMGR 的回退。
3. 正式 10 项参数（board.toml）未变；`security_bypass=true` 仍成立，直到
   VerifiedRoot 与 Image4 ignition 落地后统一清理。

## 1. 时间线与关键失败点

| 镜像 | 做法 | 实机结果 | 判定 |
| --- | --- | --- | --- |
| ufs142 | AMFI 一字补丁：`0x4935914` 的 `bl 0x494E640`（`0x9400634b`）改成跳回 epilogue（`0x17ffffd6`），跳过 ConfigurationSettings 初始化；仍带 `amfi_get_out_of_my_way=1`/`kona-skip-ignition=1` | panic=0、44 boot task、8 核、backboardd 存活 | 诊断旁路成立，但 AMFI **未初始化**，安全策略被跳过 |
| **ufs143** | 官方路线：`CONFIG_XNU_SHENG_PMGR=1` + `drivers/PMGRNub` + `sheng-platform-power.patch`；删除 `UfsVrStub` weak stub；删除 `amfi_get_out_of_my_way=1`、`kona-skip-ignition=1`；不再打一字补丁 | panic=0、AMFI 无 `"No PMGR?"`（官方 PMGRNub 生效）、`cpus=8 avail=8 run=7`；**boot task=0**，pid1 卡在 sysctl `security.mac.img4.ignition_blob`（wd 行 `sysctl_mib=103.101.116.100`） | **AMFI 成功**；失败点是 Image4 ignition，与 AMFI/PMGR 无关 |
| **ufs144** | ufs143 仅加回登记过的 `kona-skip-ignition=1`（16 项参数），AMFI 仍原版 + PMGRNub、仍不打补丁 | panic=0、**boot task=44**（到 `launchd_cache_loader`）、`cpus=8 avail=8 run=7`、PMGRNub 生效（`pmgr2: enter/nub meta/pmgr meta/nub allocated/fake provider`）、AMFI 无 `"No PMGR?"`、backboardd(pid=55) 已 exec、t≈190 s 窗口内 SpringBoard 未退出 | **上机判据全部通过** |

## 2. 删除了哪些 hack（逐项）

| # | 移除项 | 旧实现 | 现在 | 证据 |
| --- | --- | --- | --- | --- |
| 1 | `scripts/patch-amfi-skip-init.py` 一字补丁 | 把 AMFI ConfigurationSettings 冷块 `0x4935914` 的 `0x9400634b`（`bl 0x494E640`）改成 `0x17ffffd6`，让初始化直接返回 | 不再调用；镜像实际字仍为 **`0x9400634b`**（`build-ufs143.sh`/`build-ufs144.sh` 断言，否则 `AMFI_STILL_PATCHED` 中止）。脚本保留为 `UNIXNU_DIAGNOSTIC_AMFI=1` 时的可选诊断，构建不启用 | `docs/boot-ufs143.md` §6、`docs/boot-ufs144.md` §5 |
| 2 | `amfi_get_out_of_my_way=1` | 官方 boot-arg 诊断开关，改变安全策略 | 从参数集删除；`payload.json` 15/16 项参数中均无该项 | payload.json 参数表 |
| 3 | `drivers/KonaUfs/UfsVrStub.c` 的 weak `sheng_pmgr_run()` 空桩 | 只用于满足 payload 打包守卫，注释自述“不是 AMFI PMGR 契约实现” | 删除；内核 `_sheng_pmgr_run` 来自 provider 归档（强符号 `S`） | commit `ufs143: drop the UfsVrStub weak sheng_pmgr_run stub` |
| 4 | “预链接 `com.apple.driver.ApplePMGR` kext 就够了”的假设 | ufs138–ufs141 在同一 roots 下仍 panic `"No PMGR?"` | 改为在 AMFI 之前由 `sheng_pmgr_run()` 发布**真实 `ApplePMGRNub` 实例**（原版类 + 原版 `init`） | `docs/amfi-official-audit.md` §2、`docs/boot-ufs143.md` §3 |

## 3. 新增的官方输入与 8796 ABI 事实

| 输入 | 落点 |
| --- | --- |
| PMGR 集成开关 | `configs/instantnoodlep_defconfig`：`CONFIG_XNU_SHENG_PMGR=y`；构建脚本先 `./unixnu defconfig instantnoodlep_defconfig` 由 defconfig 生成 out 树 `.config`，并对旧 out 树做幂等修复（配置源=defconfig） |
| PMGR 调用点 | `patches/xnu/sheng-platform-power.patch`，进 8796 设备 series；在 `bsd_init()` 的 `bsd_bufferinit()` 之后、日历初始化之前调用 `sheng_pmgr_run()` |
| provider 本体 | `drivers/PMGRNub/PMGRNub.cpp`：按名字取预链接 `ApplePMGRNub` 类，调用原版 `ApplePMGRNub::init`，`nub+0x88` 置 NULL |
| provider 归档 | `scripts/build-pmgr-nub.py`（core 树）→ `build/sheng-platform-power/libShengPlatformPower.a`，由 `CONFIG_XNU_SHENG_PMGR` force-load |
| 启动参数 | `kona-...`/`pmgr=2`/`native-ufs-root=1` 等正式 10 项 + 已登记诊断项 |

**ABI 事实（审计的 320/321 是 iOS 17 参考值）**：本 8796 内核
`ApplePMGRNub::readAon @0x48C183C` / `writeAon @0x48BFEC4` 使用 vtable
**`+0x9b8`/`+0x9c0`（slot 311/312）**；`nub+0x88 == NULL` 时读返回 `0xffffffff`、
写 no-op，正是审计要求的 bridge 契约。`ApplePMGR` 类大小 `0x4b8a8` 与参考一致。
**留给真正电源后端的数据缺口**（不阻塞 AMFI）：340 槽 `ApplePMGR : IOPMGR`
vtable 继承表与 311/312 槽绑定、原始构造/析构/`gMetaClass` 地址；PMGR 寄存器与
AON CSR 偏移；时钟/电源域 ID 表；AVS/CPR 电压表；provider `+0xe4` 语义。

**布局差异**：官方 fuxi/UniXNU-sheng 参考把 `ShengPlatformPower.cpp` 放在板级
package（`package/`），本设备把最小 publisher 放在 driver 层
`drivers/PMGRNub/PMGRNub.cpp`，构建脚本仍在 core `scripts/`、归档名沿用
`build/sheng-platform-power/libShengPlatformPower.a`；这是为 8796 的
`ApplePMGRNub` 发布路径选择的最小布局，不改变 AMFI 契约。

## 4. 保留的诊断开关与删除条件

| 开关/项 | 当前为什么必须 | 删除条件 |
| --- | --- | --- |
| `kona-allow-unverified=1` | 未验证 root 的 rootauth panic 降级（`zzz-rootauth-bypass.patch`） | VerifiedRoot 发布真实签名的 root volume 并验证 |
| `kona-cs-attach-nocheck=1` | `ubc_cs_blob_add()` 拒绝 dyld-cache blob 时绕过 MACF/AMFI 策略检查（`zzz-map-track.patch`） | VerifiedRoot/真实 code-signing blob 就位 |
| `cs_debug=1` | AMFI/代码签名诊断输出 | 与 VerifiedRoot/正式 AMFI 一起清 |
| `kona-publish-reverse=1` | ADT 发布顺序；ufs139/140 证明移除后 AMFI 在 PMGR 之前初始化而 panic | PMGR 无条件在 AMFI 之前发布，或顺序不再影响 AMFI |
| `kona-skip-ignition=1` | **当前必须**：去掉后 pid1 在 `security.mac.img4.ignition_blob` 阻塞（ufs143 `boottask=0`，`sysctl_mib=103.101.116.100`） | Image4 ignition producer/dispatch 实现，并在实机验证 pid1 不再阻塞；然后删除该开关与登记 |
| `serial=3` | 串口控制台/OBS 证据通路 | 控制台/证据路径不再需要，或官方参数表变化 |

正式 10 项参数（`board.toml`）不变；以上诊断项全部**不进入**正式参数集。
`kona-skip-ignition=1` 的登记见 `porting.toml` [diagnostics]（ufs143/ufs144 两条）。

## 5. 已知未实现项：Image4 ignition

- **现象**：ufs143 去掉 `kona-skip-ignition=1` 后 panic=0、AMFI 已通过、8 核正常，
  但 `boottask=0`，pid1 卡在 sysctl `security.mac.img4.ignition_blob`
  （看门狗行 `sysctl_mib=103.101.116.100`）。
- **性质**：Image4 ignition producer/dispatch 是独立功能，不是 AMFI/PMGR 缺陷；
  不能靠继续删/加 AMFI 开关解决，也**不得**回退 AMFI 一字补丁。
- **临时处置**：`kona-skip-ignition=1`（`patches/xnu/zzz-ufs48-ignition-owner.patch`
  内的 `PE_parse_boot_argn`，把该 sysctl 查询短路为 `ENOENT`），已登记为当前必须。
- **完成定义**：实现 Image4 ignition producer/dispatch（ignition blob 的产生、
  授权/策略与 pid1 sysctl 分发）并在实机确认 pid1 不再阻塞，随后删除开关。

## 6. 合规审查清单（逐项）

| 审查项 | 结果 |
| --- | --- |
| AMFI 是否仍依赖诊断旁路 | **否**：无 `amfi_get_out_of_my_way`、无一字补丁；AMFI 走正常 ConfigurationSettings（官方 PMGRNub） |
| 官方 PMGR 输入是否真实启用 | 是：`CONFIG_XNU_SHENG_PMGR=y`、series patch、provider 归档、强符号 `_sheng_pmgr_run` |
| 实机判据 | panic=0；boot task=44；`cpus=8 avail=8 run=7`；PMGRNub 生效；用户态 backboardd(pid=55) 已 exec、t≈190 s SpringBoard 未退出 |
| 正式参数集是否被污染 | 否：正式 10 项不变；诊断项在 `configs/ufs14x-sec.toml` overlay |
| 删除条件是否登记 | 是：`porting.toml` [diagnostics] 逐项（含 `kona-skip-ignition=1` 的 Image4 ignition 条件） |
| 可复现性 | 构建走 `/opt/in2020/build.lock`、`JOBS=6`；`scripts/build-ufs144.sh` 断言 AMFI 字未变；每个步骤独立 commit（注明 AMFI 官方化）；设备仓 `git status` 为空 |
| 未实现项是否诚实登记 | 是：Image4 ignition 单列，`security_bypass=true` 不隐藏 |
| 产物哈希 | ufs143 `79ccbc17c8989b04d76d26b808cbd147`；ufs144 `de782b6cc6d60a45d19e3a30d817b860`（kernel `921abb2f…`、payload `d886de6c…`、FD `90043951…`） |

## 7. 证据与提交

- 规格与背景：`docs/amfi-official-audit.md`（PMGR 契约、失败条件、最小修复路径）。
- ufs143：`docs/boot-ufs143.md`（构建、离线验证、实机失败点与判定）。
- ufs144：`docs/boot-ufs144.md`（构建、16 项参数、实机通过、上机判据逐项）。
- 设备登记：`porting.toml` [diagnostics] 的 ufs143 实机结果、`kona-skip-ignition=1`
  必须性与删除条件、ufs144 构建与参数。
- 关键 commit（AMFI 官方化标注）：provider builder、provider 移植、series patch、
  删除 UfsVrStub stub、ufs143 recipe、ufs143 records、ufs144 recipe
  （`e99bee7`）与 ufs144 records。
- 判据核心（官方化定义）：**AMFI ConfigurationSettings 不再打 `"No PMGR?"` 一字
  补丁也能通过**，且 ufs144 实机在 boot task=44、8 核、用户态正常的前提下成立。

## 8. 剩余步骤（不阻塞本终审结论）

1. 上机已通过；后续每次改动重跑 `scripts/build-ufs144.sh` 的 AMFI 未打补丁断言。
2. VerifiedRoot 落地后统一删除 `kona-allow-unverified`/`kona-cs-attach-nocheck`/
   `cs_debug`。
3. Image4 ignition producer/dispatch 实现并实机验证后删除 `kona-skip-ignition=1`
   （及 `porting.toml` 对应登记）。
4. 真正的 SM8250 `ShengPlatformPower` 电源后端按 §3 的数据缺口单独立项，不影响
   AMFI 官方化结论。
