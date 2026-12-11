# cpu-8core：把 8 核 SMP 合入设备仓主线

日期：2026-12-11。分支 `cpu-8core`，基于 `origin/main`
（`e41945f docs: mark AMFI route A selected and in progress, keep route B transitional`）。

改动来自隔离克隆 `/opt/in2020/ufs54cpu-dev` 里已经上机验证过的 CPU 工作
（该克隆基于 `8162555 display: boot-ufs53q baseline with write=0/install=0` 的干净显示基线）。
本分支只把其中 **3 个必要文件** 移植到主线；显示实验线、UFS/ignition/Data/carrier/trust cache
改动和只读诊断补丁 `zzz-smp-diag.patch` 都不在 PR 内。为了让设备仓自己的
`porting-record.yml` 检查通过，另更新了 `porting.toml` 的记录（见 §1.3）。

---

## 1. 改动清单

| 文件 | 改动 | 行数 |
| --- | --- | --- |
| `patches/xnu/native-smp-secondary.patch` | 新增补丁：`MAX_CPUS` 4→8；`start.s` 的 MPIDR 掩码取 Aff0+Aff1 | +24 |
| `patches/xnu/series` | 在 device series 里注册该补丁（带注释） | +8 |
| `board.toml` | `[payload] kernel_args` 追加 `smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1`（11→15 项），并补注释 | +10/−1 |
| `docs/cpu-8core.md` | 本文件 | 新增 |
| `porting.toml` | configuration/cpu/packaging/usb-debug 四个 area 的 findings/evidence 记录本次改动 | 记录 |

### 1.1 补丁内容

`pexpert/pexpert/arm64/board_config.h`（BCM2837/arm64 段）：

```c
-#define MAX_CPUS                       4
+#define MAX_CPUS                       8 /* SM8250 (kona): 4x Cortex-A55 + 4x Cortex-A77, eight slots */
```

`osfmk/arm64/start.s` 复位向量：

```c
-#if HAS_CLUSTER
-	and		x0, x15, #0xFFFF					// CPU number in Affinity0, cluster ID in Affinity1
+#if HAS_CLUSTER || defined(BCM2837)
+	and		x0, x15, #0xFFFF					// CPU number in Affinity0, cluster ID in Affinity1 (SM8250 numbers cores in Affinity1: Aff0 is 0 on every core)
 #else
 	and		x0, x15, #0xFF						// CPU number is in MPIDR Affinity Level 0
 #endif
```

SM8250 的每个核在 MPIDR 里都报 Aff0=0，用 Affinity1 编号；原来的 `0xFF` 掩码会让所有
secondary 都落到 boot CPU 的 `cpu_data` 上，所以必须放宽到 `0xFFFF`。

### 1.2 启动参数

`board.toml [payload] kernel_args` 现在是 15 项，新增：

- `smp=1`：ArmCpu 的 `probe()` 只在这个参数下创建 seven secondary nubs；
- `cpumask=0xff`：`ml_parse_cpu_topology` 接收 ADT `/cpus` 的全部 8 个条目，cpu_id 0..7 按 DT 顺序映射到 MPIDR 0x000..0x700；
- `armcpu-self-ipi=1`：每个核给自己发一个 IPI，让 XNU 清 `SIGPdisabled`，跨核 IPI 才会投递；
- `armcpu-spi-ipi=1`：IPI 走 GICD pending 的 SPI 1008..1015（bit0 是 core0）；普通的 `ICC_SGI1R` 路径在 IN2020 上不投递。

### 1.3 不在本 PR 内的内容

- `configs/instantnoodlep_defconfig`：验证分支只加了 3 行注释（说明 `MAX_CPUS` 由补丁抬高、
  secondary 由 `smp=1` 启动），主线不需要这条注释，故未纳入；说明放在本文件 §1.1/§1.2。
- `patches/xnu/zzz-smp-diag.patch`：只读诊断补丁，仅在 PR 描述与本文 §3 里引用，不进 series。
- 显示实验线（`zzz-display*`、`GopFramebuffer`、`build-gop-legacy-display.py` 等）、
  UFS/ignition/Data/carrier/trust cache 与 PMGR 改动。
- `porting.toml` 只更新“记录”字段（findings/evidence），不改构建行为；不更新它
  `porting-record.yml` 会对 `board.toml`/`patches/**` 的变化报错。

---

## 2. 构建验证（本分支）

环境：`/opt/in2020/build-lock.sh` 的 flock 串行化，`JOBS=6`，
`UNIXNU_DIAGNOSTIC_AMFI=1`（AMFI ConfigurationSettings 字节补丁），
`XNU_NATIVE_PAN=1`，`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`，隔离 out 目录
`/opt/in2020/out-cpu8core`。命令等价于：

```sh
cd /opt/UniXNU
flock 9>/opt/in2020/build.lock
./unixnu build kernel  -D /opt/in2020/cpu-8core-dev --os ios-16.5-20F66 --out /opt/in2020/out-cpu8core -j 6 \
    --data-ramdisk /opt/in2020/payload/data.dbr
./unixnu build payload -D /opt/in2020/cpu-8core-dev --os ios-16.5-20F66 --out /opt/in2020/out-cpu8core -j 6 \
    --data-ramdisk /opt/in2020/payload/data.dbr \
    --trust-cache /opt/UniXNU/out/ipsw/20F66/096-04088-077.dmg.trustcache \
    --uefi /opt/in2020/uefi-instantnoodlep \
    --kernel-arg build-tag=cpu8core --kernel-arg native-ufs-root=0
python3 ./unixnu bootimg -D /opt/in2020/cpu-8core-dev --os ios-16.5-20F66 --out /opt/in2020/out-cpu8core \
    --uefi /opt/in2020/uefi-instantnoodlep \
    --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
    --dtb /opt/in2020/data/partitions/fdt.dtb \
    -o /opt/in2020/boot/boot-cpu8core.img
```

> 说明：主线 `board.toml` 目前没有 `pmgr=2`，`drivers/KonaUfs/UfsVrStub.c` 也没有
> 显示线那份 `sheng_pmgr_run` bring-up stub（AMFI route A 还在进行中），因此
> `native-ufs-root=1` 的 payload 会被 unixnu 的 `check_native_root()` 拒绝。
> 上面的 payload 用 `--kernel-arg native-ufs-root=0` 构建，并改用 `board.toml`
> 白名单里的 stock trust cache。**这是构建验证用的镜像，不是上机候选**；
> CPU 补丁本身与 UFS/PMGR 无关（见 §4 风险）。
> 另外，冷 out 目录需要 `tree/build/storage-abi/interface-audit.json`，而没有任何
> board 配方会生成它（upstream UniXNU 已知问题；已有 out 树把它当缓存带着）。
> 本次从 `out-ufs54cpu2` 复制了同一份 pinned ABI 记录
> （sha256 `d3fedca3ff798e051a3504e7f60bba40c58a10d95e74874625476656c73d113b`，
> 190 slots，`static_derived=true`），它不随本次产物发布。

构建耗时（`/opt/in2020/cpu8core-timing.txt`，冷树 + 已有 ccache，单次成功的完整一轮）：

| 阶段 | 秒 |
| --- | ---: |
| kernel（含 prelink） | 79 |
| payload | 3 |
| bootimg | 2 |
| **合计** | **84** |

产物（`/opt/in2020/out-cpu8core`，日志 `/opt/in2020/cpu8core-{kernel,payload,bootimg}.log`）：

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-cpu8core.img`** | **`751621d91c85e18a31030b2a34531925`** | `b0f9c5ca1b6b066ad19a075ba621838eb044264855830f1938c25cb75640e93b` | 139,321,344 |
| `out-cpu8core/…/kernel/kernel.macho` | `901f27b207e720e6ffa5148a2d1b6ff1` | `93631d9df099cade165cb73fd50b0cb600aed16f840d70748e32df4cc692fa1f` | 55,861,248 |
| `out-cpu8core/…/payload/payload.img` | `b5d3b3eca55f4a06941495b111d79593` | `7361e9e9963af994fd7f8985a03c8d36b3b1ea34bf04e9eaae51daf44d7d650b` | 134,217,728 |
| `/opt/UniXNU/out/ipsw/20F66/096-04088-077.dmg.trustcache`（输入，未改） | `a34056870bd9fd08520b65855875ea33` | `df0f60fd05b7c312ad0fddb5c85d8adf97b487e8500518337bc4cbde3ca73ea7` | 66,265 |

一致性/结构核验（全部通过）：

- `payload.json` 的 `kernel_sha256` == `kernel.macho` 的 sha256（`93631d9d…`）：**是**；
- boot 镜像内 payload 起始于文件偏移 `0x402000`，该切片 md5 == 磁盘 `payload.img`
  （`b5d3b3ec…`）：**是**（尾部 901,120 B 是镜像尾）；
- 未剥离的补丁后源码：`board_config.h` 的 `MAX_CPUS` == 8（BCM2837 段），
  `start.s` 为 `#if HAS_CLUSTER || defined(BCM2837)` + `#0xFFFF`；
- 目标文件 `osfmk/DEVELOPMENT/start.o` 反汇编（`llvm-objdump -d`）：

  ```
  420: 92403de0   and  x0, x15, #0xffff
  428: 91020023   add  x3, x1, #0x80
  ```

  即 Aff0+Aff1 掩码 `0xffff` 已生效，`add x3, x1, #0x80` 是 `MAX_CPUS×16 = 8×16 = 0x80`
  的 CPU 槽偏移；
- 生成的 `hardware.dtb` 有 **8 个 `cpu@` 节点**（`cpu@0/100/200/300/400/500/600/700`）；
- payload 的 kernel args 确实是 15 项，含 `smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1`。

---

## 3. 实机验证证据（引用，未重新刷机）

CPU 改动的上机证据来自显示线隔离克隆的 `boot-ufs54cpu3`（同一套 3 个文件 +
只读诊断补丁 `zzz-smp-diag.patch`），本次没有刷机：

- image `boot-ufs54cpu3.img`（139,321,344 B）md5 **`8b28b927c6df89f726279e851fcf84b7`**，
  sha256 `e25c5517a16567772cb633a1a7083d57c9581c2e02f57e884b394ef93a175e4b`；
- 内核 `kernel.macho` md5 `554d3b217e7a9296f94056916d8ace8f`；
- payload `payload.img` md5 `c81cec197ead4bafb486af118d26437d`；
- 日志（经 USB/串口控制台，`kona_diag_safe()` 门控）：

  ```
  kona cpu: cpus=8 boot=3 avail=8 run=7
  kona cpu: step=0,7,7,7,7,7,7,7 fail=0,0,0,0,0,0,0,0 psci=0,0,0,0,0,0,0,0
  kona alive: t=1 cpus=8 boot=0 …（t=2 boot=6、t=3 boot=4）
  ```

判读：`cpus=8` 说明 ADT/cpumask/MAX_CPUS 三处都对；`avail=8` 是调度器已收编 8 个
处理器；`run=7` 与 7 个 secondary 的 `step=7`（跑到 `initCPU` 末尾/running）说明 7 颗
secondary 都起来了（boot 核自己的 step 保持 0 属正常）；`fail=0`、`psci=0` 表示没有
ArmCpu 失败码、没有 PSCI CPU_ON 拒绝。心跳在 t=1/2/3 分别落在 boot 0/6/4，说明
`cpu_number()` 与多核调度都在工作。

---

## 4. 风险

1. **本 port 首次启用 SMP**：这条线此前只有 boot CPU 被 XNU 收编，8 核是第一次；
   上机只看到启动/心跳，没有跑负载，多核并发下的锁、定时器、GIC 断言仍需长跑验证。
2. **SPI IPI 只在 IN2020 上验证过**：`armcpu-spi-ipi=1` 使用 GICD pending 的 SPI
   1008..1015（bit0 = core0）。别的板/别的 GIC 配置没有验证；如果这些 SPI 与其它
   外设冲突，需要重新路由或回到 `ICC_SGI1R` 路径再调。
3. **DEBUG 内核断言**：`DEVELOPMENT` 配置带大量 `assert`/`panic`；本构建只验证到
   “8 核启动 + 心跳”，没有做压力/长稳，首次 SMP 的竞态可能在负载下才暴露。
4. **未刷机**：本 PR 分支的镜像用 `native-ufs-root=0` + stock trust cache 构建，
   只做构建与结构校验；§3 的上机证据引用的是显示线的 `boot-ufs54cpu3`。
5. **主线现状（与 CPU 无关，不在本 PR 内）**：主线缺 `pmgr=2` / sheng PMGR 集成
   （AMFI route A 进行中）、`board.toml` 的 trust cache 白名单不含显示线的合并缓存、
   冷 out 目录需要预置 `storage-abi/interface-audit.json`。CPU 补丁不依赖这些，
   但把这条分支做成可上机镜像之前需要先补齐。

---

## 5. 文件

- 补丁：`patches/xnu/native-smp-secondary.patch`
- series：`patches/xnu/series`
- 参数：`board.toml [payload] kernel_args`
- 记录：`porting.toml`（configuration/cpu/packaging/usb-debug）
- 构建脚本：`/opt/in2020/cpu8core-build.sh`（等价命令见 §2）
- 日志：`/opt/in2020/cpu8core-{kernel,payload,bootimg}.log`、`/opt/in2020/cpu8core-timing.txt`
- 只读诊断（未进 PR）：`patches/xnu/zzz-smp-diag.patch`（在验证克隆里）
