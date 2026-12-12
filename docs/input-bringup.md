# IN2020（OnePlus 8 Pro / SM8250 / iOS 16.5）触控与输入适配报告

日期：2026-12-10　分支：`input-dev`（独立 worktree `/opt/in2020/input-dev`）
文档依据：<https://unixnu.com/zh/porting/input>（先读后做）

## 1. 结论：控制器型号与最小可行路径

设备 DT（`dts/instantnoodlep.dts` 的 `&i2c_touch` / `touchpanel@48`）已经采集到：

| 项目 | 值 | 来源 |
| --- | --- | --- |
| 控制器 | **Samsung S6SY791**，`compatible = "sec-s6sy791"` | 设备 DT |
| 总线 | GENI I2C `i2c@a94000`，`compatible = "qcom,i2c-geni"`，reg `0xa94000+0x4000`，GIC SPI 358 | SoC dtsi |
| I2C 地址 | `0x48` | 设备 DT `reg` |
| 中断 | TLMM GPIO 39，`interrupts = <39 0x2008>` | 设备 DT |
| 复位 | TLMM GPIO 38，低有效 | 设备 DT `reset-gpio` |
| 触摸矩阵 | 17 TX × 38 RX，最多 10 点 | 设备 DT |
| 坐标 | panel/display 均为 `0x59f × 0xc60`（1439×3168） | 设备 DT |
| Pad 控制器 | `tlmm: pinctrl@f000000`，`qcom,kona-pinctrl`，stride `0x1000` | SoC dtsi |

文档给出的模板是 **Novatek NT36532 + `QcomGeniSpi` + `ShengNovatekTouch` + `ShengHidInput`**。
它与本机不匹配：IN2020 是 **Samsung S6SY791 over I2C**，不是 Novatek over SPI；核心仓组件目录（`/opt/UniXNU/components.toml`）也没有任何 Samsung/Himax/Goodix 传感器组件。

因此最小可行路径按文档的分阶段探针来定：

1. **阶段 1（本次已实现并编译进内核）**：`touch=1` 只读设备树，打印 touch 节点、GENI I2C 控制器、TLMM 节点属性，证明 payload 里的 board DTB 到达内核且触控路径仍在。
2. **阶段 2（本次一并实现）**：`touch=2` 额外只读映射 kona TLMM pad 块，打印 GPIO 38/39 的 `ctl`/`io` 寄存器。
3. **阶段 3/4（未做，见第 6 节缺什么）**：I2C 传输 → 芯片识别 → 固件/帧解析 → `native_touch_*` 快照 → HID 发布。

## 2. 输入栈需要哪些组件 / switch

### 已有

- **IOHIDFamily**：iOS 16.5 profile 的 prelink roots 已包含 `com.apple.iokit.IOHIDFamily`
  （`profiles/os/ios-16.5-20F66/profile.toml`），所以 HID 内核框架本身在镜像里。
- **HID 设备层**：`ShengHidInput` 组件存在，读 `native_touch_*` seqlock 快照并发布
  `IOHIDDevice`（digitizer + consumer 报告）。
- **开机阶段按键**：固件里的 `KonaKeysDxe` 读 PMIC 键，属于 UEFI 阶段，不需要内核驱动。
- **boot-progress 面板日志**：`zzz-boot-progress.patch` 已把 `kprintf` tee 到
  面板控制台，所以 `touch=1|2` 的诊断行会直接显示在开机画面上。

### 需要新写（本阶段未写）

- **S6SY791 传感器驱动**：GENI I2C 传输、芯片 ID/复位时序、固件加载、帧解析、
  `native_touch_*` 快照发布。这是 HID 发布的前置条件。
- **HID 发布路径**：`ShengHidInput` 的现有构建配方只支持 arm64 iOS 17
  （`build-sheng-hid-input.py` 明确拒绝 iOS 16.5；`build-sheng-source-drivers.py`
  需要 profile pin 住 IOHIDFamily 源码，本 profile 没有）。iOS 16.5 的
  IOHIDFamily 2031 之前 ABI 必须先从 8796.122.4 kernelcache 反推/确认，才能
  安全发布 digitizer。
- **PMIC 供电**：2.8 V / 1.8 V 触控供电仍是手机 DT 的 phandle，`porting.toml`
  记录为 input 的 blocker。

### switch 约定

| switch | 含义 | 本阶段 |
| --- | --- | --- |
| `touch=1` | DT 资源检查（无 MMIO） | 已实现 |
| `touch=2` | 额外只读 GPIO 38/39 pad 寄存器 | 已实现 |
| `touch=3` | 重置芯片 + 读 chip id（需 I2C 驱动） | 未实现 |
| `touch=4` | 下载固件 + 扫描 + 帧解析 | 未实现 |
| `touch-hid=1` | 发布 HID digitizer | 未实现（等 ABI） |
| `buttons=1` | 内核 HID consumer 按键 | 未实现（开机按键走固件） |
| 构建 switch | `CONFIG_XNU_EXTRA_LD_ARCHIVES` force-load 诊断归档 | 已加 |

## 3. 本次改动（文件与行号）

新增：

- `drivers/In2020Input/TouchDiag.c`（171 行）
  - `in2020_be32()` L40，`in2020_prop()` L54，`in2020_tlmm_check()` L98，
    `in2020_input_diag()` L133
  - 只用 `SecureDTFindEntry` / `SecureDTGetProperty` / `ml_io_map` / `kprintf` /
    `PE_parse_boot_argn`；无总线访问、无复位脉冲、无中断。
- `drivers/In2020Input/README.md`（53 行）：板级事实、阶段说明、缺什么。
- `scripts/build-in2020-input.py`（123 行）：复用内核 `pe_kprintf.o.json`
  编译记录编译诊断，产出 `build/in2020-input/libIn2020Input.a`。
- `patches/xnu/zzz-in2020-input-diag.patch`（新增，hunk 在 `bsd_init()` 的
  `boot_progress_stage("bsd_init enter")` 之后插入弱调用）。

修改：

- `board.toml:224`：`archives` 增加 `"build-in2020-input.py",`
- `configs/instantnoodlep_defconfig:40`：
  `CONFIG_XNU_EXTRA_LD_ARCHIVES="-Wl,-force_load,{tree}/build/in2020-input/libIn2020Input.a"`
- `patches/xnu/series:15`：追加 `zzz-in2020-input-diag.patch`

未触碰：`drivers/KonaUfs`、`patches/xnu/zzz-rootauth-bypass|zzz-exec-diag|zzz-mount-diag|zzz-shared-region-diag|zzz-cryptex-probe|zzz-systemos-mount`、board 的 `kona-*` / `native-ufs-*` 参数。

## 4. 本地构建验证（不上机）

环境：Linux/WSL2，核心仓 `/opt/UniXNU`，独立 worktree `/opt/in2020/input-dev`
（分支 `input-dev`，提交 `cd7e97a`），独立输出 `/opt/in2020/out-input`
（不与 UFS 主线的 `out/` 共享）。内核按 `DEVELOPMENT`、OS `ios-16.5-20F66` 构建。

内核命令：

```sh
./unixnu build kernel -D /opt/in2020/input-dev --os ios-16.5-20F66 \
  --out /opt/in2020/out-input -j 6 \
  --data-ramdisk /opt/in2020/payload/data.dbr --unique-chip-id a6cefefc
```

结果 `rc=0`。日志关键行：

```text
kernel: patch zzz-in2020-input-diag.patch
kernel: archive-10-build-in2020-input
kernel: .../kernel/kernel.macho sha256 6416737a1f6180a7b34423f72aab7dec533e01d472014b6552d8728b0fbe8ec4
```

产物：`kernel/kernel.macho`，**md5 `9cb0a21cba875d130c29594acdc37a9e`**，
size 55,828,480 B；`llvm-nm` 可见 `_in2020_input_diag`（0xfffffff0079ca158），
证明归档确实被 force-load 进内核。诊断归档
`build/in2020-input/libIn2020Input.a`：14,072 B，sha256
`d2e1edd3140fc59d248829309bd80a61730c169bb5c3c3d51e9d91643b79f5c7`，
导出 `_in2020_input_diag`，仅导入 5 个内核符号
（`PE_parse_boot_argn`、`SecureDTFindEntry`、`SecureDTGetProperty`、`kprintf`、`ml_io_map`）。

payload 命令（注意必须显式给 `--uefi` 与 `--trust-cache`）：

```sh
./unixnu build payload -D /opt/in2020/input-dev --os ios-16.5-20F66 \
  --out /opt/in2020/out-input -j 6 \
  --uefi /opt/in2020/uefi-instantnoodlep \
  --trust-cache /opt/in2020/out-input/ipsw/20F66/096-04088-077.dmg.trustcache \
  --data-ramdisk /opt/in2020/payload/data.dbr --unique-chip-id a6cefefc
```

结果 `rc=0`。日志关键行：

```text
trust cache: 66265 B source -> 66248 B fileset (66240 B Apple v2 cache), sha256 96f873df1f5b6b39
payload: .../payload/payload.img (128 MiB)
```

产物：`payload/payload.img`，**md5 `319f0b8c727cc60e8d66ce8f4032fc1f`**，
sha256 `20a020247209e0257686c754dc8360f02692a45c051c0506edc0f3323695588b`，
134,217,728 B。`payload.json`：`size_mib=128`、
`trust_cache_sha256=df0f60fd…`、`unique_chip_id=0xa6cefefc`、
`kernel_args` 与 board 一致（**未含 `touch=`**，即当前镜像行为不变）。

复现注意（属于设备仓/UFS 线的既有构建顺序，不是输入线引入）：

- 全新 `--out` 的第一次 `build kernel` 会先跑 bootstrap pass，而该 pass 不带归档；
  本板选择了 `QcomXnuUsbDebug`，其补丁直接调用模块符号，于是 bootstrap 链接失败。
  UFS 线的工作树一直有编译记录，所以没暴露这个问题。本次用主线已完成的 pass
  产物补了 `startup.o.json` 和 `link.filelist` 后才继续；干净 CI 需要先修这个
  顺序问题。
- `KonaUfs` 归档需要 `build/storage-abi/interface-audit.json`（由已完成的 kernel
  pass 生成），新 out 同样从主线补齐。
- payload 不给 `--trust-cache` 时，runtime 会生成 `owner-trust.bundle`，而
  `payload.py` 的 v2 转换会把它当单 cache 解析并报 entry count 错误；显式传
  `096-04088-077.dmg.trustcache`（sha256 `df0f60fd…`）即可。

## 5. 加进启动镜像时要改哪些行

前置：主人确认已看到开机 logo 后，再把 `input-dev` 合入 UFS/SystemOS 主线。

1. **合并分支**：`git merge input-dev`（或 cherry-pick `2e3fb5a`）。已用 UFS 线真实
   已打补丁的 `bsd_init.c` 验证：`zzz-in2020-input-diag.patch` 能在
   `zzz-boot-progress` + USB + 全部 UFS zzz 补丁之后 `git apply` 成功（hunk 落在
   `boot_progress_stage("bsd_init enter")` 之后，UFS 补丁不碰这一行）。
2. **board.toml 第 158 行** `[payload] kernel_args = [...]`：在数组里加
   `"touch=1"`（只做 DT 资源检查）或 `"touch=2"`（再读 GPIO pad）。这是**唯一**
   需要为诊断改的启动镜像行；不加则驱动代码不执行，镜像行为与现在完全一致。
3. 若只合并构建接线、暂时不上诊断：不要加 `touch=` 参数即可；`CONFIG_XNU_EXTRA_LD_ARCHIVES`
   只影响链接，不改变无参数时的启动行为。
4. 将来接 HID 时再改：`board.toml [components] include` 加传感器/HID 组件、
   `[os_overrides...kernel] archives` 加对应配方、`touch-hid=1` 进 kernel_args，
   并先完成 S6SY791 驱动与 iOS 16.5 IOHIDFamily ABI。

## 6. 缺什么 / 风险

1. **无 S6SY791 协议**：公开组件目录没有 Samsung 触控驱动，芯片 ID/帧格式需要
   从厂商源码或 Android 驱动移植；本次只做到资源检查。
2. **无 SM8250 GENI I2C 驱动**：核心仓只有 SPI（`QcomGeniSpi`）；sheng 参考的
   `package/GeniI2c.c` 是 SM8550 常量。且 SoC dtsi 的 `i2c@a94000` 缺
   `clocks`、`pinctrl-0/1`、`clock-frequency`、`iommus`，需要先补 DT。
3. **iOS 16.5 HID ABI 未适配**：现有 HID 配方是 iOS 17 / IOHIDFamily 2031.120.4；
   本 profile 的 IOHIDFamily 在 8796.122.4 kernelcache 里，需要 ABI 记录后才能发布。
4. **供电未 port**：触控 2.8 V / 1.8 V 仍是 PMIC phandle。
5. **坐标缩放**：panel 是 1439×3168，固件 framebuffer 是 1080×2376；将来 HID
   发布必须按 0.75 缩放（`porting.toml` 已记录）。
6. **未上机**：`touch=1|2` 的实际面板输出、GPIO pad 值都未在设备上验证。
