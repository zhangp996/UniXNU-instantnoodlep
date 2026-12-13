# boot-ufs55：显示 ufs54i + 8 核 SMP 合并镜像

日期：2026-12-11。工作树 `/opt/in2020/ufs52b-dev`（branch `ufs52b-dev`，HEAD
`d25bcac display: boot-ufs54i backtrace PACized-frame fallback`）。本地构建，
**未刷机**。

---

## 1. 合并点与冲突

### 1.1 合并点

| 改动 | 现状 | 处理 |
| --- | --- | --- |
| `patches/xnu/native-smp-secondary.patch`（`MAX_CPUS 4→8`、`start.s` `0xFF→0xFFFF`） | 文件已在工作树（`??` untracked），内容=CPU 线版本 | 直接复用；并用 ufs54i 已构建的 `start.o` 反汇编确认它**早已生效**（见 §3） |
| `patches/xnu/series:9` 注册该补丁 | 已在主线（ufs54i 之前的显示提交里带入） | 保持不变；它只改 `pexpert/.../board_config.h` 与 `osfmk/arm64/start.s`，与所有 `zzz-display*`/`zzz-ufs*` 补丁**文件不相交**，顺序无依赖，放在 series 开头（第 9 行）即可 |
| `board.toml:167` `kernel_args` | 已含 `smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1`（随显示提交 `2726ea2` 带入） | 保持不变；正式参数里原有的 `-v debug=… native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1` 全在 |
| 显示侧运行参数（`kona-skip-ignition=1`、`offline-legacy-*`、`artwork-display-gamut=sRGB`、`kona-legacy-start=1`、`kona-legacy-register=0`） | 一直通过 payload CLI `--kernel-arg` 传入，不在 board.toml | **逐字保留**（见 §3 payload args），只把 `build-tag` 换成 `ufs55` |
| **新增** `patches/xnu/zzz-smp-diag.patch`（只读 SMP 诊断） | 来自 CPU 线 `ufs54cpu3`，主线此前没有 | 追加到 `patches/xnu/series:273`（在 `zzz-ufs54i-backtrace.patch` 之后）；对主线 xnu-work `patch --dry-run` 无 offset/fuzz，干净应用 |
| `configs/instantnoodlep_defconfig` 三行注释 | 工作树里已有（`M`，纯注释） | 保留，不影响 `.config` |

### 1.2 冲突

**没有冲突。** 原因：8 核的两处实质改动（`MAX_CPUS/start.s` 补丁、`smp=1` 等
启动参数）在更早的显示提交里就已经随主线提交（`git log -S` 命中
`d25bcac` / `2726ea2`），而显示实验的改动集中在 `zzz-display*`、`zzz-ufs54i*`、
`scripts/LegacyDisplayProbe.cpp` 与 payload CLI 参数，二者没有同文件/同 hunk
重叠。本次唯一“新合并”的是只读诊断补丁，它只动
`bsd/dev/arm/systemcalls.c` 的心跳函数。

### 1.3 需要提醒的仓库卫生问题

`patches/xnu/native-smp-secondary.patch` 被已提交的 `patches/xnu/series` 引用，
但文件本身仍是 **untracked**（`??`）。当前工作树能构建；但一个干净的
`git clone`/checkout 会缺这个文件而 patch 步骤失败。提交这一轮改动时应
`git add patches/xnu/native-smp-secondary.patch patches/xnu/zzz-smp-diag.patch`。

---

## 2. 构建

- 锁：整个 kernel→payload→bootimg 序列在**同一个 `flock` 持有
  `/opt/in2020/build.lock`** 内连续执行（`build-lock.sh` 本身就是 flock + exec，
  这里等价但避免三步之间被别的构建插入）；显示线 worker 已暂停，未并发。
- `JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、`XNU_NATIVE_PAN=1`、
  `UNIXNU_UNIQUE_CHIP_ID=a6cefefc`，out 复用 `/opt/in2020/out-ufs52y`。
- 耗时：整条命令 **约 108 秒**（kernel ~100 s：XNU 重新解包+打补丁，只有
  `systemcalls.c` 变化所以复用了其余对象；payload ~2 s；bootimg ~2 s）。
- 脚本：`/opt/in2020/ufs55-build.sh`；日志 `/opt/in2020/ufs55-{kernel,payload,bootimg}.log`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs55.img`** | **`2f63c7d568dd0590055aa640d735c5a5`** | `4731aee14066e8ac3f42edda8b1d54cc515a7f37b603a4cea4ce969f68ba29e3` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `d6a1d85d06a3f000e9ed062052f2513f` | `3d487b14e9d6ed010dd8b22db061b415e6adecf1e8db88aeb3a860210284b04b` | 56086528 |
| `out-ufs52y/…/payload/payload.img` | `1a69733492a8a227bb37bb83c5eb75b4` | `38844043eeac372c7df7836af15afa75ca5180ae67f384eaa3435b8bb7006bd4` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（未改） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 最终参数行（显示参数原样保留 + CPU 参数）：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1
kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2
offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1
kona-legacy-register=0 build-tag=ufs55
-v debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1
kona-publish-reverse=1 smp=1 cpumask=0xff armcpu-self-ipi=1 armcpu-spi-ipi=1
```

---

## 3. 离线核验

| 项 | 结果 |
| --- | --- |
| `start.o` 复位向量 | `and x0, x15, #0xffff` + `add x3, x1, #0x80`（= MAX_CPUS 8 × 16）**是** |
| ADT `/cpus` | `hardware.dtb` 里 **8** 个 `cpu@` 节点（0x0/0x100/…/0x700） |
| kernel 里的显示符号/字符串 | 315 处命中 `kona legacy-display` / `IOMobileFramebufferLegacy` / `AppleCLCD`；含 `kona legacy-display: IOFB properties … w=1080 h=2376 bpr=4320 size=10264320 IOFramebuffer=0`、`default-surface prepared=%d`、`attach(disp0)=%d`、`start(original path, disp0)=%d`、`isMainDisplay=%d` |
| SMP 诊断字符串 | `kona alive: t=%llu cpus=%u boot=%d …`、`kona cpu: cpus=%u boot=%d avail=%u run=%u` 已在 kernel |
| 补丁应用 | `ufs55-kernel.log` 里 `zzz-smp-diag` 已应用 1 次 |
| payload kernel hash | `payload.json.kernel_sha256` == `kernel.macho` sha256（`3d487b14…`）**是** |
| boot 内 payload | ramdisk（偏移 `0x402000`）md5 == 磁盘 `payload.img`（`1a697334…`）**是** |

---

## 4. 上机期望

### 4.1 SMP（新增只读证据，t=1 与每 5 s）

```
kona alive: t=1 cpus=8 boot=0 pid1_state=2 …
kona cpu: cpus=8 boot=0 avail=8 run=7
kona cpu: step=7,7,7,7,7,7,7,0 fail=0,0,0,0,0,0,0,0 psci=0,0,0,0,0,0,0,0
```

- `cpus=8`：ADT+cpumask(0xff)+MAX_CPUS(8) 三件事都对；
- `avail=8`：调度器已上线 8 个处理器；`run=7` + 七个 `step=7`：7 个 secondary
  都跑到 running（boot 核自己的 step 保持 0，正常）；
- 若 `cpus=8` 但 `avail=1/run=0`：secondary 没起来，看 `step/psci` 区分
  CPU_ON 被拒（`psci≠0`）、入口/GIC 停住（`step 5/6`）或 nub 未建（`step 0`）。
- 心跳每 5 s 两行，不影响显示路径。

### 4.2 显示（ufs54i 行为，`kona-legacy-start=1`）

```
kona legacy-display: probe after SystemOS/Data mount (post-mount stage)
kona legacy-display: IOFB properties … w=1080 h=2376 bpr=4320 size=10264320 IOFramebuffer=0
kona legacy-display: kona-legacy-start=1 (present=1)
kona legacy-display: default-surface prepared=1
kona legacy-display: attach(disp0)=1
kona legacy-display: start(original path, disp0)=1
kona legacy-display: isMainDisplay=1
kona legacy-display: start succeeded; registerService deferred (kona-legacy-register=0)
```

期望 `prepared=1 / attach=1 / start=1 / isMainDisplay=1`；`IOFramebuffer=0` 是
ufs54g/ufs54i 的既有几何口径（1080×2376、bpr 4320）。

---

## 5. 风险与边界

- 这是**首次把 SMP 与显示 ufs54i 放一起**：`kona cpu:` 在显示 probe 之前就会打出
  第一拍，因此即使显示后续出问题也能先确认 8 核状态。
- 其余 SMP 风险与之前相同：本 port 首次多核（DEBUG 内核断言、backboardd
  watchdog）、`armcpu-spi-ipi=1` 的 GICD 挂起 SPI 路径未在本机验证、
  `sched-slowcpus` 无解析器/无 E/P 调度。
- 诊断补丁只读，不改 SMP/显示逻辑。
- 未刷机；`hardware_tested=false`。未触碰 `/opt/in2020/ufs54cpu-dev` 的任何
  分支（该克隆当前是 detached HEAD @8162555，本地没有 `cpu-8core` 分支；
  本轮只从中读取了两个补丁文件）。

## 6. 改动文件

- `patches/xnu/series`：追加 `zzz-smp-diag.patch`（第 273 行）
- `patches/xnu/zzz-smp-diag.patch`：新增（只读诊断，3129 B）
- `patches/xnu/native-smp-secondary.patch`：沿用（untracked，建议提交时 `git add`）
- `configs/instantnoodlep_defconfig`：沿用已存在的三行注释（`M`，纯注释）
- 报告：本文件 + `boot-ufs55.json`；构建脚本 `/opt/in2020/ufs55-build.sh`
