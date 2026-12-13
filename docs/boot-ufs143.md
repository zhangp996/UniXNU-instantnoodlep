# boot-ufs143：AMFI 官方化——XNU_SHENG_PMGR + ApplePMGRNub provider

> 本地构建通过，**已上机**（2026-12-13，镜像 md5 `79ccbc17c8989b04d76d26b808cbd147`）：
> panic=0，AMFI 不再打 `"No PMGR?"` 补丁也能过（官方 PMGRNub 生效）、8 核正常，但
> **boot task=0**——pid1 卡在 sysctl `security.mac.img4.ignition_blob`；ufs144 加回
> 登记过的 `kona-skip-ignition=1` 处理该已知未实现项（见 `docs/boot-ufs144.md`）。
> 本镜像执行 `docs/amfi-official-audit.md` 的“官方正解”：**不再对 AMFI
> ConfigurationSettings 打一字补丁**，也不再传 `amfi_get_out_of_my_way=1`；AMFI 的
> PMGR 检查由内核在 `bsd_init()` 早期发布的真实 `ApplePMGRNub` 自然满足。

## 1. 目的与背景

- ufs141/ufs142 实机：8 核（`cpus=8 avail=8 run=7`）、boot task 推进，但 AMFI 的
  `ConfigurationSettings.cpp:152` 仍 panic `"AMFI: No PMGR?"`；ufs142 用
  `scripts/patch-amfi-skip-init.py` 把 `0xFFFFFFF004935914` 的 `bl 0x494E640`
  （`0x9400634B`）改成跳回 epilogue 的 `b`（`0x17FFFFD6`），让 AMFI 初始化**被跳过**。
- 那只是诊断旁路。官方输入 `XNU_SHENG_PMGR` 与 provider 在本设备仓库一直是 0 处
  （审计 §0/§5），本轮把它们接上：PMGR nub 在 AMFI 之前发布，AMFI 走正常初始化。

## 2. 改动（每项独立 commit，均注明 AMFI 官方化）

| 项 | 落点 | commit |
| --- | --- | --- |
| provider 构建器 | `scripts/build-pmgr-nub.py`（core 树）→ `build/sheng-platform-power/libShengPlatformPower.a` | `pmgr: add the ShengPlatformPower provider archive builder` |
| provider 本体 | `drivers/PMGRNub/PMGRNub.cpp`（device 树） | `pmgr: port the ShengPlatformPower/ApplePMGRNub provider for SM8250` |
| 内核开关 | `configs/instantnoodlep_defconfig`：`CONFIG_XNU_SHENG_PMGR=y`；并同步持久化的 out 树 `.config` | 同上 |
| PMGR 调用点 | `patches/xnu/sheng-platform-power.patch` + `patches/xnu/series`（8796 树 `git apply --check` exit 0） | `pmgr: put sheng-platform-power.patch into the 8796 device series` |
| 移除包装符号 | `drivers/KonaUfs/UfsVrStub.c` 删除 weak `sheng_pmgr_run()` 空桩 | `ufs143: drop the UfsVrStub weak sheng_pmgr_run stub` |
| 启动参数 | `configs/ufs143-sec.toml`：删除 `amfi_get_out_of_my_way=1` 与 `kona-skip-ignition=1` | `ufs143: official-AMFI boot recipe without the diagnostic arguments` |
| 构建脚本 | `scripts/build-ufs143.sh`：走锁 + JOBS=6，并断言 AMFI 未被补丁 | 同上 |

**不再调用** `scripts/patch-amfi-skip-init.py`（脚本保留为 `UNIXNU_DIAGNOSTIC_AMFI=1`
下的可选诊断，但 ufs143 的构建脚本显式 `unset UNIXNU_DIAGNOSTIC_AMFI`，并断言内核里
该字仍是原始 `0x9400634b`；若已变成 `0x17ffffd6` 则 `AMFI_STILL_PATCHED` 中止）。

**保留**（等 VerifiedRoot 一起清）：`kona-allow-unverified=1`、
`kona-cs-attach-nocheck=1`、`cs_debug=1`、`kona-publish-reverse=1`；另加串口
`serial=3`。正式 10 项参数不变。

## 3. 官方路线在 8796 上的 ABI 事实与缺口

审计给出的 `ApplePMGRNub` slot 320/321 与 provider 返回 `0xffffffff` 是 **iOS 17
参考内核**（UniXNU-sheng）的编号；本 8796（16.5/20F66）内核的实测契约不同：

| 项 | iOS 17 参考（审计） | 本 8796 内核 |
| --- | --- | --- |
| `ApplePMGRNub` AON 读 | vtable `+0xa00`（slot 320） | `ApplePMGRNub::readAon @0x48C183C`，vtable **`+0x9b8`（slot 311）** |
| `ApplePMGRNub` AON 写 | vtable `+0xa08`（slot 321） | `ApplePMGRNub::writeAon @0x48BFEC4`，vtable **`+0x9c0`（slot 312）** |
| provider 为空 | 读 `0xffffffff`、写 no-op | **完全相同**：`nub+0x88 == NULL` 时读返回 `0xffffffff`、写直接返回 |
| `ApplePMGR` 类大小 | `0x4b8a8` | `0x4b8a8`（一致） |

因此本镜像的**最小 SM8250 ShengPlatformPower 实现**是：用 kernelcache 自带的
`ApplePMGRNub` 类分配真实实例、调用其原版 `init`，并让 `nub+0x88` 为 NULL——这正是
审计要求的 bridge 契约（provider 返回 `0xffffffff`、不触碰真实电源硬件）。它不实现
电源域，但满足 AMFI。

**仍需补齐的 SM8250 数据（留给真正的电源后端，不阻塞 AMFI）**：

1. `ApplePMGR : IOPMGR` 在本 8796 上的完整 vtable 继承表（340 槽，AON 槽位 311/312，
   不是参考内核的 320/321），以及 `ApplePMGR` 构造/析构与 `gMetaClass` 的原始绑定地址；
2. PMGR 寄存器基址与 AON CSR 偏移、时钟/电源域 ID 表、AVS/CPR 电压表；
3. `ApplePMGRNub::init` 对 provider 的 `+0xe4` 语义（本实现用它让 init 把
   `nub+0x88` 清 0），以及真正的 provider 表如何绑定本 kernelcache 的原始实现。

参考 `ShengPlatformPower.cpp`（`/opt/in2020/ref-unixnu-sheng/package/`）硬编码了 iOS 17
的 340 槽表与原始地址，不能直接用于 8796；本轮按“缺口 + 最小实现”处理，**没有退回
一字补丁或 `amfi_get_out_of_my_way`**。

## 4. 配方

```sh
cd /opt/UniXNU
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_DIAGNOSTIC_AMFI UNIXNU_UNIQUE_CHIP_ID JOBS
export JOBS=6
# build-ufs143.sh 还会把 CONFIG_XNU_SHENG_PMGR=y 补进持久化的 out/.config
./unixnu build kernel -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --out /opt/in2020/out-ufs52y --config /opt/in2020/ufs52b-dev/configs/ufs143-sec.toml -j 6
./unixnu build payload -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --out /opt/in2020/out-ufs52y --config /opt/in2020/ufs52b-dev/configs/ufs143-sec.toml -j 6
python3 ./unixnu bootimg -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --out /opt/in2020/out-ufs52y --config /opt/in2020/ufs52b-dev/configs/ufs143-sec.toml \
  -o /opt/in2020/boot/boot-ufs143.img
```

`scripts/build-ufs143.sh` 在 kernel 之后、payload 之前断言：

```sh
python3 scripts/patch-amfi-skip-init.py "$KERNEL" --dry-run | grep '0x9400634b ->'
```

即内核里的 AMFI ConfigurationSettings 冷块仍是原始 `bl 0x494E640`；只有官方 PMGR
路线能让镜像过 AMFI。

## 5. 参数表（payload.json，15 项）

| # | 参数 | 类别 |
| --- | --- | --- |
| 1 | `kona-allow-unverified=1` | 安全开关（保留到 VerifiedRoot） |
| 2 | `kona-cs-attach-nocheck=1` | 安全开关（保留到 VerifiedRoot） |
| 3 | `cs_debug=1` | 安全开关（保留到 VerifiedRoot） |
| 4 | `kona-publish-reverse=1` | 板级/顺序开关（保留到 VerifiedRoot） |
| 5 | `serial=3` | 串口控制台设备（OUTPUT\|INPUT） |
| 6 | `-v` | 正式 |
| 7 | `debug=0x14e` | 正式 |
| 8 | `boot-progress=1` | 正式 |
| 9 | `-no_slto_panic` | 正式 |
| 10 | `kextlog=0xfff` | 正式 |
| 11 | `native-ufs-root=1` | 正式 |
| 12 | `pmgr=2` | 正式（payload 守卫：恰好一个，且内核导出 `_sheng_pmgr_run`） |
| 13 | `qcom-usb-debug=1` | 正式（组件） |
| 14 | `smp=1` | 正式 |
| 15 | `armcpu-spi-ipi=1` | 正式 |

已删除：`amfi_get_out_of_my_way=1`（诊断安全开关）、`kona-skip-ignition=1`
（只短路 pid1 的 ignition-blob sysctl，与 No PMGR 无关）。

## 6. 离线验证（构建产物）

| 检查 | 结果 |
| --- | --- |
| 构建日志应用补丁 | 第一次 kernel 日志 `kernel: patch sheng-platform-power.patch`；prepared 树 `bsd_init.c:1174-1175` 含 `sheng_pmgr_run()` |
| provider 归档 | `build/sheng-platform-power/libShengPlatformPower.a`，1 个成员 `PMGRNub.o` |
| PMGR 调用点 | `bsd_init.o`：`U _sheng_pmgr_run` + `ARM64_RELOC_BRANCH26 _sheng_pmgr_run @0xc18` |
| 内核强符号 | `llvm-nm --defined-only kernel.macho` → `_sheng_pmgr_run` = `S` `0xfffffff007a4572c` |
| 链接后的调用 | `_bsd_init` = `0xfffffff0076f582c`；`0xfffffff0076f5f7c: 940d3dec bl 0xfffffff007a4572c <_sheng_pmgr_run>` |
| AMFI 未打补丁 | dry-run：`0x1adc914: 0x9400634b -> 0x17ffffd6`；镜像实际字 **`0x9400634b`**（原始 `bl 0x494E640`） |
| provider 日志串 | `pmgr2:` 在内核字符串中 8 条（enter/nub meta/pmgr meta/nub allocated/published 等） |
| provider 原始入口 | `0x48BF468` = `0xd10243ff`（`ApplePMGRNub::init`）、`0x48BF3DC` = `0xa9bd57f6`（factory） |
| payload 守卫 | `payload` exit 0（要求 `native-ufs-root=1`、恰好一个 `pmgr=2`、强 `_sheng_pmgr_run`） |

## 7. 产物与四个 md5

| 产物 | 大小 | md5 | sha256 |
| --- | --- | --- | --- |
| `out-ufs52y/…/kernel/kernel.macho`（未打 AMFI 补丁） | 56,635,392 B | `6dc440d5ec6928a5d2d48b16639c71c0` | `b413ce085236587cc8651e0f6e73195e3c0dfd43ca6b07ded5ec88b5bdc99ab2` |
| `out-ufs52y/…/payload/payload.img` | 134,217,728 B | `833a1891b9c3b89d7626ae31ec936a7d` | — |
| `/opt/in2020/boot/boot-ufs143.img` | 139,321,344 B | `79ccbc17c8989b04d76d26b808cbd147` | — |
| UEFI FD（固定输入） | 4,194,304 B | `90043951faa74391714b7d4a69bb3c3f` | — |

`payload.json` 的 `kernel_sha256` = `b413ce08…`（与 kernel.macho 一致），
`payload_kernel_sha256` = `daa9efa7…`（payload FAT 内嵌副本，是
`patch-xnu-entry-probe.py --panic-screen --no-reset` 之后的 sha256；FAT 内该文件
md5 = `faed5dafda5b10152e72a42800747a39`，其 `_sheng_pmgr_run` 仍为强符号、
AMFI 字仍为 `0x9400634b`），`kernel_args` 为上文 15 项
（`amfi_get_out_of_my_way=1` 与 `kona-skip-ignition=1` 均不在其中）。

干净树证据：构建前后 `git -C /opt/in2020/ufs52b-dev status --porcelain` 为空
（本轮改动全部提交，`.build-ufs143-*.log` 被 `.gitignore` 覆盖）；core 树仅新增
`scripts/build-pmgr-nub.py`（已提交），其余本地输入改动先于本任务、未触碰。

## 7.5 实机结果（2026-12-13）

| 项 | 结果 |
| --- | --- |
| panic | **0** |
| AMFI `"No PMGR?"` | **未出现**；AMFI ConfigurationSettings 走正常初始化，镜像 `0x4935914` 仍为原始 `0x9400634b`（没有一字补丁） |
| 官方 PMGRNub | **生效**（`pmgr2: published nub`、`AMFI: PMGRAON latched to: ffffffff`） |
| 8 核 | `kona cpu: cpus=8 avail=8 run=7` |
| boot task | **0** |
| pid1 阻塞点 | sysctl `security.mac.img4.ignition_blob`（wd 行 `sysctl_mib=103.101.116.100`） |

结论：**AMFI = 原版 + PMGRNub（官方 `XNU_SHENG_PMGR`）已达成**；`boottask=0` 是
Image4 ignition producer/dispatch 未实现，与 AMFI/PMGR 无关。ufs144 只加回登记过的
`kona-skip-ignition=1` 处理该已知项（见 `docs/boot-ufs144.md`）。

## 8. 上机判据

**核心判据：AMFI ConfigurationSettings 不再依靠 `"No PMGR?"` 一字补丁也能通过。**

1. panic=0，日志**没有** `AMFI: No PMGR?`（`@<fffffff0040619c4>:152`）。
2. AMFI 走正常初始化：串口出现 `pmgr2: published nub … (provider 0, read 0xffffffff)`、
   `AMFI: PMGRAON latched to: ffffffff`、`AMFI: finished: …`；`pmgr2:` 至少到
   `published nub`，没有 `ApplePMGRNub class not initialized` /
   `ApplePMGR::init address mismatch`。
3. 8 核：`kona cpu: cpus=8 avail=8 run=7`；`kona bootargs` 含 `smp=1 armcpu-spi-ipi=1`。
4. boot task 出现并推进（`boottask` 非 0）。
5. 用户态正常：launchd/backboardd 进入用户态，无 rootauth/AMFI panic。
6. 若仍 panic：记录 panic 地址与行号、最后一条 `pmgr2:` 日志、完整参数表；按
   `docs/amfi-official-audit.md` §3.8 的方向修 provider，不回退一字补丁。

## 9. 风险

- 未上机；`pmgr2` 的 `ApplePMGRNub::init` 地址（`0xFFFFFFF0048BF468`）与
  factory（`0xFFFFFFF0048BF3DC`）按 `-0xdcc000` slide 固定，构建期已核对首字
  （`0xd10243ff`/`0xa9bd57f6`）；若地址漂移，代码会打印
  `ApplePMGRNub::init address mismatch` 并回退基类 init（不满足 AMFI，可据此定位）。
- 最小 provider 的 `readAon` 返回 `0xffffffff`、`writeAon` 空操作：满足 AMFI 契约，
  但不是真实 SM8250 电源管理后端；真正的 `ShengPlatformPower` 需 §3 列出的数据。
- nub 实例若未跑原版 `init` 会被 `OSMetaClass::serialize()` 判 obsolete（boot-pmgr1
  的真实故障）；本实现调用原版 init，构建日志与代码路径均以此为准。
- 剩余安全开关仍使 `security_bypass=true`；VerifiedRoot 落地后统一清理。
