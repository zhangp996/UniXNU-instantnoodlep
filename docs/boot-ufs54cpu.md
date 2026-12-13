# boot-ufs54cpu：IN2020（SM8250）8 核 CPU 调度

日期：2026-12-11。范围：**只动 CPU/SMP**，本地构建验证，不刷机。

参考仓库：`ye3912/unixnu-oneplus-8-pro`（同设备 OnePlus 8 Pro / IN2020，iPadOS
17.7.11-21H461 profile）。取件方式：Windows 侧 `gh`（WSL 内 GitHub TLS 被拦）：

```sh
gh api repos/ye3912/unixnu-oneplus-8-pro/tarball/main > ref.tar.gz   # 4.3 MB，tar -xzf
# 或逐文件：gh api repos/ye3912/unixnu-oneplus-8-pro/contents/<path> --jq .content | base64 -d
```

参考仓库把 SM8250 公共部分 vendored 在 `support/UniXNU-sm8250-common`（`feeds.toml`
指向它），所以下面的“参考仓库”包含该子目录。

---

## 1. 参考仓库的 CPU/SMP 相关项

### 1.1 `dts/` 的 CPU 节点

- `dts/instantnoodlep.dts:3-4`：`/dts-v1/; /include/ "sm8250.dtsi"`。板级 dts **不含**
  `cpu@N` 本体，8 个节点全部来自 SoC dtsi。
- `support/UniXNU-sm8250-common/dts/sm8250.dtsi:21-28`：8 个节点
  `cpu0..cpu7`，`reg = <0 0x0> … <0 0x700>`，**全部** `compatible = "arm,cortex-a77"`，
  **没有 `enable-method`**，**没有 `cpu-map` / cluster 子节点**。
- `dts/instantnoodlep.dts:32-41`：唯一板级 CPU 补充是调度标签
  `unixnu,cluster-type = "E"`（cpu0-3）/ `"P"`（cpu4-7）。注释写明“The P group
  contains two EPSS domains. The tags describe scheduling only.”
- 拓扑来源：MPIDR + `cluster-type` 属性，不是 `cpu-map`。

### 1.2 `board.toml` 的 `[payload] kernel_args`

- `board.toml:88`：
  `["-v","serial=3","debug=0x14e","sheng-pmgr=2","native-ufs-probe=36","offline-key-events=1"]`
  ——**正式参数里没有 `sheng-smp=`、`cpumask=`、`sched-slowcpus=` 或任何 `armcpu-*`**。
- 8 核的启动参数记录在证据文件 `evidence/r1-boot-config.toml:13`：
  `... sheng-smp=1 sheng-smp-core=1 armcpu-redist-ipi=1 armcpu-self-ipi=1 cpumask=0xff ...`
  ——即 SMP 是**上机实验开关**，没有进正式 payload。
- `porting.toml` 的 8 核推进记录（`[area] id = in2020-p4-*`）：
  - `:852`：`MAX_CPUS=8`、`MAX_CPU_CLUSTERS=1`，保留 `cpumask=0x93` 四核控制组；
  - `:867` `cpumask=0xd3`（5 核）、`:897` `cpumask=0xf3`（6 核）、`:912` `cpumask=0xf7`（7 核）；
  - `:927`：`cpumask=0xff` + 显式 affinity→slot 校验，8 个物理 CPU 全开。
  - 全程 **`sched-slowcpus` 未使用**；也没有任何 A55/A77 slow-CPU 参数。

### 1.3 `configs/instantnoodlep_defconfig`

- `configs/instantnoodlep_defconfig:14`：`CONFIG_XNU_ARMCPU=y`。
- **没有** `MAX_CPUS` / `NCPU` / SMP 相关 CONFIG（全文 1821 B）。`MAX_CPUS` 完全由
  XNU 补丁改 `board_config.h`；参考仓库用
  `patches/xnu/sm8250-p4-eight-slot-control.patch`（`MAX_CPUS 4 → 8`）。
- 其余相关：`CONFIG_XNU_DT_PANIC_REGION=y`、`CONFIG_XNU_NATIVE_PAN=y`、
  `CONFIG_XNU_ARM_DT_PLATFORM=y`。

### 1.4 `patches/xnu` 里 SMP / secondary 启动补丁（`series:40-48`）

| 补丁 | 作用 |
| --- | --- |
| `sm8250-p2-single-secondary.patch` | 把 `native_smufs_cpu_nub_selected()`（`iokit/Kernel/IOPlatformExpert.cpp`）从“`sheng-smp` 选 logical<8”收紧为“默认单核，只有 `sheng-smp` + `sheng-smp-core=1` 才放 CPU1” |
| `sm8250-p2-reset-affinity.patch` | `osfmk/arm64/start.s` 复位向量把 MPIDR 掩码从 `0xFF`（Aff0）改成 `0xFFFF`（Aff0+Aff1），注释：“IN2020 CPU_PHYS_ID includes Aff1. Aff0 alone aliases CPU1 to CPU0.”；并在 `cpu.c`/`arm_init.c` 加 `ARMCPU-P2R` 打印 |
| `sm8250-p3-three-core.patch` / `p3-four-core.patch` | `cpumask=0x13` / `0x93` + 校验 `0x100→1, 0x400→2, 0x700→3`，放 logical 1-2 / 1-3；`cpu.c`、`arm_init.c` 打印范围放到 `1..3` |
| `sm8250-p4-eight-slot-control.patch` | `pexpert/pexpert/arm64/board_config.h`：**`MAX_CPUS 4 → 8`**，`MAX_CPU_CLUSTERS` 仍 1 |
| `sm8250-p4-five/six/seven-core.patch` | 逐级 `cpumask=0xd3/0xf3/0xf7` + affinity 校验，放 logical 4/5/6 |
| `sm8250-p4-eight-core.patch` | `cpumask=0xff` 且校验 `0x000→boot(0),0x100→1,…,0x700→7`，`last_secondary=7`；打印范围 `1..7` |
| `sm8250-p4-edge-scheduler.patch` | `armcpu-edge` 的 cluster 迁移矩阵（与 core 数无关，最后加） |

参考实现的架构要点：**nub 发布门控在 XNU 内核里**（`IOPlatformExpert.cpp` 的
`native_smufs_cpu_nub_selected`），secondary 启动走内核 `cpu_start()` →
`PE_cpu_start()`；ArmCpu kext 只负责 CPU_ON 前/后的寄存器准备。这与本工程不同（见 §4）。

---

## 2. 我们工程（`/opt/in2020/ufs52b-dev`，branch `ufs52b-dev`）现状

### 2.1 dts

- `dts/instantnoodlep.dts:8`：`/include/ "sm8250.dtsi"`；`include_dirs = ["soc:dts"]`
  指向 `/opt/in2020/UniXNU-sm8250-common/dts`。
- `dts/instantnoodlep.dts:25-27`：`/cpus { timebase-frequency = <0x124f800>; }`，
  板级不复制 cpu 节点。
- `dts/instantnoodlep.dts:313-323`：`unixnu,adt-compatible` =
  `arm,cortex-a55`（cpu0-3）/ `arm,cortex-a77`（cpu4-7）。
  **没有 `unixnu,cluster-type`，没有 `cpu-map`。**
- `/opt/in2020/UniXNU-sm8250-common/dts/sm8250.dtsi:61-117`：8 个
  `cpuN: cpu@0/100/…/700`，`reg = <0x00 0x00> … <0x00 0x700>`，
  `compatible = "qcom,kryo"`，`enable-method = "psci"`（每个节点都有）。
- ADT 生成器 `scripts/unixnu/devicetree.py:415-437`：按 `/cpus` 子节点**顺序**生成
  `cpu0..cpu7`，`reg` 取 dtsi 的两 cell 合值（0x000…0x700 → MPIDR Aff1），
  第一个节点 `state="running"`、其余 `"waiting"`，`compatible` 取
  `unixnu,adt-compatible`，只有声明了 `unixnu,cluster-type` 才写 `cluster-type`。

### 2.2 `board.toml` 的 kernel_args（改动前）

- `board.toml:159`（改后 `:167`）：
  `["-v","debug=0x14e","boot-progress=1","-no_slto_panic","kextlog=0xfff","native-ufs-root=1","pmgr=2","qcom-usb-debug=1","kona-publish-reverse=1","build-tag=in2020"]`
  ——**改动前没有任何 SMP / cpumask / armcpu 参数 → 只有 boot CPU 上线。**

### 2.3 defconfig

- `configs/instantnoodlep_defconfig:6`：`CONFIG_XNU_ARMCPU=y`。
- 同样**没有** `MAX_CPUS`/`NCPU`/SMP CONFIG。

### 2.4 patches / XNU 源码事实

- `patches/xnu/series`（13501 B）与 `patches/xnu/*.patch`：**没有**任何 SMP /
  secondary / MAX_CPUS / `sheng-smp` 补丁（改动前）。`soc:patches/xnu/series`
  指向的 `UniXNU-sm8250-common` 只有 `configs/`、`dts/`、`kits/`，没有 patches 目录。
- XNU 源码（8796，`.cache/xnu-work`）：
  - `pexpert/pexpert/arm64/board_config.h:91-97`，BCM2837 块：
    `#define MAX_CPUS 4`、`MAX_CPU_CLUSTERS 1`。→ 内核最多 4 个槽。
  - `osfmk/arm64/start.s:147-153`：复位向量 `#if HAS_CLUSTER … #else and x0,x15,#0xFF`；
    BCM2837 未定义 `HAS_CLUSTER`（只有 `H13.h:39` 定义），所以只取 Aff0。
  - `osfmk/arm64/machine_routines.c:936-1120`：`ml_parse_cpu_topology()` 读 `/cpus`
    子节点顺序、`:947` 读 `cpumask`、`:1037` `#if HAS_CLUSTER … #else
    phys_cluster_id = (cluster_type == P)`（SMP 类型恒 0 → 单 cluster）。
  - `osfmk/arm64/cpu.c:898`（`cpu_start() cpu: N`）、`:946` `PE_cpu_start`。
  - `osfmk/arm/arm_init.c:771`：`arm_cpu_init(): cpu %d online`。
  - `osfmk/kern/processor.c:1069`：`processor_should_kprintf()` 只在
    `REASON_CLPC_SYSTEM` 时静默；本平台无 CLPC → 每个 secondary 都会打印。
  - 全树 grep 不到 `sched-slowcpus` / `slowcpu` → **该内核没有这个 boot arg 的解析器**。
- ArmCpu 组件（`/opt/UniXNU/drivers/ArmCpu/ArmCpu.cpp`，本工程 `component:ArmCpu`）：
  - `:69` `ARMCPU_SMP_SLOTS 8`（8 个逻辑槽）；
  - `:390-407` `probe()`：`smp` 为 0 时 secondary 的 nub 直接返回 nullptr，
    `ml_get_cpu_number(id)>=8` 也拒绝 → **`smp=1` 是 7 个 secondary 的总开关**；
  - `:1270-1300` `startCPU()`：PSCI `CPU_ON`（`0xc4000003`），入口是内核
    `LowResetVectorBase`；
  - `:776` 新核校验 `(mpidr & 0xffff) == (affinity & 0xffff)`；
  - `:785` 置 step 7（running）、`:790` 自 IPI；
  - `:910-948` `signalCPU()`：默认 `ICC_SGI1R_EL1`（SGI），`armcpu-spi-ipi=1`
    改走 `:239-245` `spiIpiSend()`（GICD_ISPENDR 软件挂起 SPI 1008..1015）；
  - `:220` `configureBootSpiIpis()`：boot CPU 在 secondary 启动前把 8 条 SPI
    路由/分组/优先级/使能全部配好；
  - `:815` boot CPU 的 `initCPU` 调 `configureBootSpiIpis()`，`:819` 再自 IPI。

---

## 3. 差异清单

| 项目 | 参考仓库 | 我们工程（改动后） | 差异/结论 |
| --- | --- | --- | --- |
| `/cpus` 节点数 | 8（来自 SoC dtsi） | 8（来自 SoC dtsi） | 一致 |
| `reg`/MPIDR | `0x0,0x100,…,0x700` | `0x0,0x100,…,0x700` | 一致（SM8250 用 Aff1 编号） |
| `enable-method` | 无 | 每节点 `psci` | 我们不依赖它（conduit 从 `/psci` 读），保留无害 |
| `compatible` | 8 个全 `arm,cortex-a77` | `unixnu,adt-compatible` = a55×4 + a77×4 | 我们的 ADT 更准确（AppleARMCPU 校验） |
| `cpu-map`/cluster 节点 | 无 | 无 | 一致 |
| 调度 cluster 标签 | `unixnu,cluster-type` E/P | 无 | **故意不同**：我们 `MAX_CPU_CLUSTERS=1` 且无 `native-smp-type-clusters`，加 E/P 会越界（见 §8） |
| 正式 kernel_args 的 SMP | 不在 board.toml（在 evidence r1 配置） | 已写入 board.toml：`smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1` | 打开方式不同：参考是实验开关，我们是正式开关 |
| 参数名 | `sheng-smp=` / `sheng-smp-core=` / `armcpu-redist-ipi=` | `smp=` / 无 core 选择 / `armcpu-spi-ipi=` | 驱动版本不同；语义等价 |
| `cpumask=` | `0xff` | `0xff` | 一致 |
| `sched-slowcpus=` | 未使用 | 无解析器 | 不设（无处可设） |
| `MAX_CPUS` | 8（`p4-eight-slot-control.patch`） | 8（`native-smp-secondary.patch`） | 数值一致，补丁来源不同 |
| 复位向量 MPIDR 掩码 | Aff0+Aff1（`p2-reset-affinity`） | Aff0+Aff1（同一补丁文本） | 一致 |
| nub 发布门控 | 内核 `native_smufs_cpu_nub_selected()` | ArmCpu `probe()` + `ARMCPU_SMP_SLOTS=8` | 架构不同 |
| secondary 启动 | 内核 `cpu_start()`→`PE_cpu_start()`（+诊断打印补丁） | ArmCpu `startCPU()` 直接 PSCI `CPU_ON` | 等价，参考的 `ARMCPU-P2R` 打印我们不需要 |
| defconfig `MAX_CPUS` | 无 | 无 | 一致（都靠补丁） |

---

## 4. 8 核最小改动方案与依据

### 4.1 ADT：8 个 cpu 节点齐全且 MPIDR 正确

**已满足，无需改动。** 依据：
`/opt/in2020/UniXNU-sm8250-common/dts/sm8250.dtsi:61-117` 已有 cpu@0/100/…/700
共 8 个节点，`reg` 两 cell 合值为 `0x000…0x700`；
`scripts/unixnu/devicetree.py:415-437` 按声明顺序生成 ADT `cpu0..cpu7`，
`reg` 写入 u32 = MPIDR 的 Aff1（SM8250 每个核 Aff0=0、Aff1=核号，见
`dts/instantnoodlep.dts:313-323` 的 4×A55 + 4×A77 注释与
参考 `support/UniXNU-sm8250-common/dts/sm8250.dtsi:21-28` 的同一组 reg）。
CPU 类型：cpu0-3 = `arm,cortex-a55`，cpu4-7 = `arm,cortex-a77`，与 SM8250
（Kryo 585 = 4×Cortex-A55@1.8GHz + 1×A77 prime + 3×A77@2.84GHz）一致。

### 4.2 内核 `MAX_CPUS >= 8`

**改动：** 新增 `patches/xnu/native-smp-secondary.patch`（来自
`/opt/UniXNU/patches/xnu/native-smp-secondary.patch`），在
`pexpert/pexpert/arm64/board_config.h` 的 BCM2837 块把
`MAX_CPUS 4 → 8`，`MAX_CPU_CLUSTERS` 保持 1。
依据：我们的 `board_config.h:94` 当前是 4；参考用同一段文本的
`sm8250-p4-eight-slot-control.patch` 把它改成 8。
**同时必须改 `osfmk/arm64/start.s`**（同补丁第二个 hunk）：
`and x0, x15, #0xFFFF` 才能把 secondary 的 MPIDR 映射到正确 `CpuDataEntries`。
依据：`start.s:147-153` 当前 `#else` 分支只取 `#0xFF`；SM8250 每个核
Aff0=0、核号在 Aff1，只取 0xFF 会让每个 secondary 都命中 boot CPU 的
`cpu_data`（参考 `sm8250-p2-reset-affinity.patch` 注释与 UniXNU alioth 记录
“every secondary core picked the boot CPU's cpu_data… Invalid kernel stack
pointer or hard-lock”）。补丁对 8796 源码 `patch --dry-run` 干净（`board_config.h`
offset -43 命中 BCM2837 块，`start.s` 无 offset）。

### 4.3 ArmCpu 启动所有 secondary

**改动：** `board.toml` 正式 kernel_args 增加 `smp=1`。
依据：`ArmCpu.cpp:390-407` 的 `probe()` 只有 `smp!=0` 且
`ml_get_cpu_number(id) ∈ [0,8)` 才为 secondary 建 nub；`:640-646`
`gSmpWanted = smp != 0`；`:1270-1300` 每个 secondary 的 `startCPU()` 发
PSCI `CPU_ON`。参考的等价开关是 `sheng-smp=1`（`evidence/r1-boot-config.toml:13`
+ `p2-single-secondary.patch`）。

### 4.4 `cpumask=`

**改动：** 增加 `cpumask=0xff`（=255）。
依据：`osfmk/arm64/machine_routines.c:947` 解析 `cpumask`；`:973-1010` 按
`/cpus` **子节点顺序**逐位消费，8 个节点 → bit0..7 对应 `cpu@0..cpu@700`；
`:972` 同一行代码禁止 `cpus=` 与 `cpumask=` 并存（否则后面 panic），我们两者都不传
`cpus=`。参考值同为 `0xff`（`porting.toml:927`、`evidence/r1-boot-config.toml:13`）。
`0xff` 显式写死，避免以后 dtsi 变化时默认 `ULLONG_MAX` 之类隐式行为。

### 4.5 IPI：`armcpu-self-ipi=1` + `armcpu-spi-ipi=1`

**改动：** 两个都加。依据：
- 没有 self-IPI，XNU 的 `cpu_signal()` 会一直跳过 `SIGPdisabled` 的核
  （`ArmCpu.cpp:786-790` 注释 + UniXNU fuxi 记录 “without armcpu-self-ipi=1 the
  kernel sends no IPI at all”）；
- 参考在同一台 IN2020 上实测 `ICC_SGI1R_EL1`（SGI）不投递
  （`porting.toml` C2 系列记录：“SGIs do not arrive … none was taken”，改用
  redistributor/SPI 挂起 IPI：`armcpu-redist-ipi=1`）。我们这版驱动没有
  redist 选项，等价物是 `armcpu-spi-ipi=1`（`ArmCpu.cpp:239-245` GICD 挂起
  SPI 1008..1015，`:220` boot CPU 预配置）。
  两者叠加：self-IPI 走 SPI 路径，能真正被取走，`SIGPdisabled` 才会清。

### 4.6 `sched-slowcpus=`（A55 慢核）

**不设。** 本工程 XNU 8796 源码树 grep 不到 `sched-slowcpus`/`slowcpu`
（参考仓库同样没用）。A55(0-3)/A77(4-7) 的分组只能靠 cluster/调度器实现，而
`MAX_CPU_CLUSTERS=1` 且缺 `native-smp-type-clusters.patch`，所以本轮**只做激活**，
不做 E/P 快慢核调度，也不改频率。`cpumask` 的位序不是“慢核编号”，不要混用。

### 4.7 不改 `cpu-map` / cluster 结构

保持 8 核全部 `cluster_type = SMP(0)`、单 cluster。若加
`unixnu,cluster-type="E"/"P"`：`machine_routines.c:1037` 的 `#else` 分支会取
`phys_cluster_id = (cluster_type==P)` = 1，而 `MAX_CPU_CLUSTER_PHY_ID =
MAX_CPU_CLUSTERS-1 = 0`，`assert(phys_cluster_id <= 0)` 失败；RELEASE 不 assert
则越界写 `cluster_phys_to_logical`，内核在 console 起来之前死掉（UniXNU alioth
记录明确写死这一组合）。

---

## 5. 实际改动（只 CPU/SMP）

1. **新增** `patches/xnu/native-smp-secondary.patch`
   - `pexpert/pexpert/arm64/board_config.h`：`MAX_CPUS 4 → 8`
   - `osfmk/arm64/start.s`：`#if HAS_CLUSTER` → `#if HAS_CLUSTER || defined(BCM2837)`，
     掩码 `0xFF → 0xFFFF`
2. `patches/xnu/series`：在文件头注册该补丁（带 6 行依据注释）。
3. `board.toml`：`[payload] kernel_args` 追加
   `smp=1`、`cpumask=0xff`、`armcpu-self-ipi=1`、`armcpu-spi-ipi=1`
   （并在参数注释块逐条说明依据）。
4. `configs/instantnoodlep_defconfig`：仅加 3 行注释说明 `MAX_CPUS=8`
   来自补丁、secondary 由 `smp=1` 启动（**无功能变更**，没有新增 CONFIG）。

未改：显示 / UFS / ignition / Data / carrier / trust cache / 诊断相关文件
（`configs/diagnostic.toml`、`scripts/LegacyDisplayProbe.cpp`、UFS、prelink
roots、`patches/unixnu` 等一律未动）。`dts/` 未改。

---

## 6. 构建与四个 md5

构建方式：锁 + `JOBS=6` + `UNIXNU_DIAGNOSTIC_AMFI=1` + `XNU_NATIVE_PAN=1`
（沿用本仓库既有 bring-up 配方，`/opt/in2020/out-ufs52y` 复用缓存）：

```sh
# kernel
cd /opt/in2020
UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 XNU_NATIVE_PAN=1 UNIXNU_DIAGNOSTIC_AMFI=1 NO_COLOR=1 \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel -D /opt/in2020/ufs52b-dev \
  --os ios-16.5-20F66 --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y -j 6 --data-ramdisk /opt/in2020/payload/data.dbr

# payload（build-tag=ufs54cpu，其余 CLI 参数同 ufs53s）
... /opt/in2020/build-lock.sh /opt/UniXNU payload ... --kernel-arg build-tag=ufs54cpu

# boot image
flock -w 600 /opt/in2020/build.lock bash -c 'cd /opt/UniXNU && \
  UNIXNU_UNIQUE_CHIP_ID=a6cefefc JOBS=6 NO_COLOR=1 python3 ./unixnu bootimg \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y --uefi /opt/in2020/uefi-instantnoodlep \
  --fd /opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd \
  --dtb /opt/in2020/data/partitions/fdt.dtb -o /opt/in2020/boot/boot-ufs54cpu.img'
```

说明：本机有其它 bring-up 构建共用同一 `out-ufs52y`，分步执行会在两步之间被改掉
`kernel.macho`/`payload.img`。因此本轮把 **kernel → payload → bootimg 三步放在同一个
`flock` 持有的锁内连续执行**，下表的 hash 与“payload 内 kernel”“boot 镜像内 ramdisk”
的一致性都取自这一次连续构建。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs54cpu.img`** | `8386827ccdaa19f85ef8195345de08d7` | `ace08f6169e21950c44a46e6c463aad3dfa8099e1dc9e77d52c4f042f4909ea8` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `d44c1dde0372e99d7d3dad6d4b2ef858` | `9d0619fd7ee00317d681335926d335b8b8123368cd4335b129386698cd38ada7` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `c9b806ce28325b64dae42c93ef3eb82a` | `b80588d928702f854bac6121bfd4155153e9d7a4475f1ee7656cf8f8496bfdda` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

构建/产物核验（同一次连续构建）：

- 构建日志 `kernel.macho sha256` 行存在：True
- payload.json 的 `kernel_sha256` 等于 `kernel.macho` 的 sha256：True
- payload.json `kernel_args` 含 `smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1`：True
- boot 镜像内 ramdisk（偏移 `0x402000`）md5 等于磁盘 `payload.img` md5 `c9b806ce28325b64dae42c93ef3eb82a`：True
- `start.o` 复位向量 MPIDR 掩码（期望 `ffff`）：`['ffff']`
- `start.o` `add x3, x1, #imm`（期望 `80` = MAX_CPUS 8 × 16）：`['80']`
- `hardware.dtb` `/cpus` 子节点：8 个（0x0, 0x100, 0x200, 0x300, 0x400, 0x500, 0x600, 0x700）

说明：`start.o` 是 8796 源码 `.cache/xnu-work/osfmk/arm64/start.s` 在 `native-smp-secondary.patch` 之后的编译结果；掩码与 `#0x80` 同时成立才说明两个 hunk 都进了内核。boot 镜像的 `kernel` 字段是 4 MiB UEFI FD（+ BootShim），`kernel.macho` 在 ramdisk 内的 payload 里，所以上面两条一致性检查是本轮交付物的关键。

- boot 镜像内 payload 的 kernel sha256：`9d0619fd7ee00317d681335926d335b8b8123368cd4335b129386698cd38ada7`
- payload.json `payload_kernel_sha256`（进入 payload 后的 kernel，已作用 `patch-xnu-entry-probe --panic-screen --no-reset`）：`c54f4c06da4bc8cd6f1b2ab479d279cc49dfd194d3f7f26243f7f78e1bff6f6d`
- payload.json `adt_sha256`：`2f279e5de4ac73fe062c60b28b888038fd46e54187faecaddcddefc808eda275`


---

## 7. 上机期望日志与 8 核验证

### 7.1 串口 / USB CDC-ACM 控制台（`qcom-usb-debug=1`）

内核在 `-v` 下会为每个核打印两条（`processor_should_kprintf` 本平台恒真）：

```
cpu_start() cpu: 0
arm_cpu_init(): cpu 0 online
cpu_start() cpu: 1
arm_cpu_init(): cpu 1 online
...
cpu_start() cpu: 7
arm_cpu_init(): cpu 7 online
```

- 出现 8 组 = 8 核全部进入 XNU 调度器；只出现 `cpu 0` = `smp=1` 没生效
  （检查 payload 参数里是否真的有 `smp=1`）。
- `ArmCpu: CPU %u registration failed: %d` panic（`ArmCpu.cpp:662`）
  = 拓扑里没有这个 logical id（检查 `cpumask` 与 `MAX_CPUS`）。
- `ArmCpu: unsupported CPU signal target` panic（`ArmCpu.cpp:914`）
  = `signalTarget()` 的 Aff0 越界，通常意味着 MPIDR 映射/start.s 掩码不对。
- 早死无 console（`Invalid kernel stack pointer` / 直接硬锁）= `start.s` 还是
  Aff0-only（补丁没进 kernel）。

### 7.2 用户态（若启动到 launchd/SpringBoard）

```sh
sysctl hw.ncpu hw.logicalcpu hw.physicalcpu      # 期望 8 8 8
```

### 7.3 主机侧符号探针

`/opt/UniXNU/scripts/probe-darwinboot-xnu.py:1067,1568-1570` 会从运行的
内核内存读 `_armcpu_smp_running`（4 B）和 `_armcpu_smp_step`（8×u32）；
8 核期望 `running=7`、`step=[7,7,7,7,7,7,7,boot]`（boot 核自己的 step 可为 7/0，
取决于路径）。这是不依赖用户态的最强证据。

### 7.4 构建产物侧（离线）

- ADT：`out-ufs52y/…/device-tree/hardware.dtb` 反编译应有 8 个 `cpuN` 节点，
  `reg` = 0/0x100/…/0x700。
- kernel：反汇编 `osfmk/arm64/start.o` 的复位向量，应为
  `and w0, w15, #0xffff` 且 `add x3, x1, #0x80`（`MAX_CPUS*16 = 128`）；
  若还是 `#0xff` / `#0x40` 则两个 hunk 都没生效。

### 7.5 `kona` 诊断打印的 cpu count

本工程没有把 `armcpu_stats_row()`（`ArmCpu.cpp:1399`）接到 board 探针上，
所以“kona 诊断打 cpu count”这一项**本版没有**；cpu count 以 §7.1 的内核行
（或 §7.2 的 `hw.ncpu`）为准。若以后要一行摘要，需要在 board 组件里调用
`armcpu_stats_row(0, …)`（返回 `[cpu wake] ipi sent=… | sched init completed=… | psci …`）。

---

## 8. 风险点

1. **本工程首次启用 SMP**：改动前本 port 从未跑过多核；8 核会第一次走到
   BCM2837 平台的 `cpu_start()/PE_cpu_start()` 路径。参考仓库到 7 核都有
   backboardd watchdog 重启记录（`porting.toml:909,914,924`），8 核本身在参考里
   仍是“待上机验证”（`:930`）。
2. **DEBUG 内核 + 多核断言**：`CONFIG_XNU_KERNEL_CONFIG="DEVELOPMENT"`。参考
   alioth 记录过 8 核下 `lock_rw.c` 的 “Taking non-sleepable RW lock with
   preemption enabled” 断言；本内核是 8796 + 大量 bring-up 补丁，风险更高。
   失败表现可能是 console 起来后立即 panic，而不是启动失败。
3. **IPI 路径未在本机验证**：`armcpu-spi-ipi=1` 用 GICD 挂起 SPI 1008..1015；
   SM8250 上这些 INTID 是否被 secure/其它固件占用未知。若不投递，核仍会跑
   （PPI 定时器是每核独立的），但会变成“聋核”，调度/同步会卡。SGI 路径
   （`ICC_SGI1R_EL1`）在同一台 IN2020 上参考已证不投递，所以默认路径不可用。
4. **不能加 cluster-type**：本内核 `MAX_CPU_CLUSTERS=1` 且无
   `native-smp-type-clusters.patch`，加 E/P 会越界/断言（§4.7）。
   A55/A77 目前是同一调度 cluster，无快慢核区分、无 DVFS/CLPC。
5. **`smp=1` 进了正式 board.toml**：这是行为变更。回退方法：从
   `board.toml:167` 的 `kernel_args` 删掉 `smp=1`（其余三个参数可留，`smp=0`
   时它们不生效），即回到单 boot CPU。
6. **cpumask 位序依赖 ADT 子节点顺序**：`machine_routines.c` 按 `/cpus` 子节点
   顺序消费位；只要 `sm8250.dtsi` 的 cpu 节点顺序保持 0x000→0x700，`0xff` 就是全 8。
   若以后有人重排/插入节点，掩码含义会变。
7. **内存/预链接**：`MAX_CPUS=8` 会增大 `cpu_data`、pmap per-CPU 数组；
   本 profile payload 128 MiB、owned 4 GiB，余量足够，但 prelink 的
   slide/roots 未改，若不启动需先确认是 SMP 还是显示/UFS 回归。
8. **“8 核上线”≠“8 核可用”**：即使 8 条 `online` 都出现，仍需验证每个核都在
   取定时器中断和 IPI（§7.3 的 step/timer 计数），参考的 5/7 核阶段都出现过
   “step=7 但定时器不涨”的聋核。

---

## 9. 时间盒与边界

- 只做本地构建，`hardware_tested=false`；未刷机。
- 本轮未改显示/UFS/ignition/Data/carrier/trust cache/诊断文件。
- 参考仓库与我们是**两套不同的 SMP 实现**（参考：内核门控 + 内核
  `PE_cpu_start`；我们：ArmCpu 驱动门控 + 驱动 PSCI `CPU_ON`），因此参数名
  （`sheng-smp` vs `smp`、`armcpu-redist-ipi` vs `armcpu-spi-ipi`）不能照抄，
  但值（`cpumask=0xff`、`MAX_CPUS=8`、Aff0+Aff1 掩码）可按 SM8250 事实对齐。

## 10. 出处

- 参考仓库 `ye3912/unixnu-oneplus-8-pro` @ main（本次取到 commit `c986bfc`）：
  `dts/instantnoodlep.dts:34-41`、`support/UniXNU-sm8250-common/dts/sm8250.dtsi:21-28`、
  `board.toml:88`、`evidence/r1-boot-config.toml:13`、`configs/instantnoodlep_defconfig:14`、
  `patches/xnu/series:40-48`、`patches/xnu/sm8250-p2/p3/p4-*.patch`、
  `porting.toml:852,867,897,912,927`。
- 本工程：`/opt/in2020/ufs52b-dev` 的 `board.toml`、`configs/instantnoodlep_defconfig`、
  `dts/instantnoodlep.dts`、`patches/xnu/`；`/opt/in2020/UniXNU-sm8250-common/dts/sm8250.dtsi`；
  `/opt/UniXNU` 的 `drivers/ArmCpu/ArmCpu.cpp`、`patches/xnu/native-smp-secondary.patch`、
  8796 源码 `pexpert/pexpert/arm64/board_config.h`、`osfmk/arm64/start.s`、
  `osfmk/arm64/machine_routines.c`、`osfmk/arm/arm_init.c`、`osfmk/arm64/cpu.c`。
- SM8250 事实（4×Cortex-A55 + 4×Cortex-A77，MPIDR 0x000/0x100/…/0x700）：
  本工程 `dts/instantnoodlep.dts:313-323` 的注释 + 参考 SoC dtsi 的同一组 reg。
