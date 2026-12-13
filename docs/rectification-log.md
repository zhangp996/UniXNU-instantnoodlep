# 一致性整改记录（item 18）

依据：`docs/conformance-report.md`。审计基线：设备仓 `678dea3`（`ufs52b-dev`），框架 fork `/opt/UniXNU` `8dfbd22`。
约束：只做本地构建/检查，不刷机；每项独立提交，提交信息标注 `conformance-report` 的偏离项编号。

## item 18 注释

| 子项 | 做了什么 | 验证命令与结果 | 剩余偏差 |
| --- | --- | --- | --- |
| 18.1 porting.toml / 记录区 | 15 个所选组件全部补区域；修正 display/input/gpu/storage/memory/configuration 的状态、组件、路径、limits；KonaUfs 非法 pin 改为 40 位已发布 commit；恢复 `--verify-components` 与官方文档段落 | `porting-record.py check --device /opt/in2020/ufs52b-dev` → `14 structured areas checked`，exit 0；加 `--verify-components` → `component revisions verified`，exit 0 | display/input/gpu 仍无 device 证据；zh 文档未同步英文段 |
| E1 构建输入落 local.toml | 新建 `unixnu.local.toml`；`config.py` 支持 `unixnu.local.toml` 基础 + `--config` 单层 overlay；`status --json` 输出 `build_config`/`build_overlay` | `unixnu status --json` → `build_config=/opt/UniXNU/unixnu.local.toml`；加 `--config configs/diagnostic.toml` → `build_overlay=...diagnostic.toml` | `UNIXNU_DIAGNOSTIC_AMFI` 与 `XNU_NATIVE_PAN` 仍是诊断构建 env，尚未并入 overlay |
| E2 porting.toml 组件区域 | 与 18.1 合并完成 | 同 18.1 | 同 18.1 |
| E3 安全/板级参数出正式集 | 正式 `kernel_args` 去掉 `kona-publish-reverse=1`、`cpumask=0xff`、`armcpu-self-ipi=1`、`build-tag=in2020`；安全开关只在 `configs/diagnostic.toml`；风险与删除条件写入 diagnostics | `grep -n 'kernel_args' board.toml` → 正式行 10 项且无上述参数；ufs138 正式镜像本地构建成功，md5 见 docs/boot-ufs138.md | 8 核是否仍起来需上机；风险与判据已写入 docs/boot-ufs138.md |
| 18.2 NativeGOPresenter 默认构建（D1） | 未开始 | — | 默认配方仍不编译 presenter |
| 18.3 DisplayTimingProbe（D2/E5） | 新增 `package/DisplayTimingProbe.cpp`（SM8250 SDE dpu=1），默认归档并弱调用 | 默认 build exit 0；`ar t` 含 `DisplayTimingProbe.o`；commit 087d9d3 | dpu=2/3 的 VIG 偏移本板 DT 未发布，标 not-ported |
| E4 defconfig 单一来源 + A650 命名 | `.config` 只由 defconfig 生成；`build-in2020-input.py` 从 `UNIXNU_DEVICE` 取板级驱动；Adreno650 输出改 `build/adreno650/libAdreno650.a`，A740 路径保留为同字节别名 | `./unixnu build kernel` exit 0；A650/A740 别名 sha256 相同；`py_compile` 通过；`git status` 无 `.config` | 内核 `CONFIG_XNU_NATIVE_ADRENO` 仍硬编码 A740 路径（兼容别名覆盖） |
| E6 固件步骤 | 记录固定 FD 的来源/命令/commit/hash；bootimg 复用，不隐式重建 | FD 4,194,304 B sha256 b5ed8475…；source 6d51b0a2…；commit 374dfa3 | 未重跑 EDK II firmware 构建 |
| E8 输出布局 | 保持 `--out /opt/in2020/out-ufs52y`；boot/FD 绝对路径写入记录 | commit f1c7b18 | 无 |
| 18.4 输入三层（D5） | 新增 GENI I2C / S6SY791 / NativeHidInput 三层骨架，编入 libIn2020Input.a（4 objects），touch=4 触发层日志 | 目标编译 PASS：4 units、sha256 6bbee6e3…；ar t 含 GeniI2c.o/S6SY791.o/NativeHidInput.o；strings 含三层日志 | 仅骨架，无 I2C 传输/芯片初始化/HID 报告；未上机 |
| 18.5 平台 DMA/SMMU 闭合（D7/D8） | porting.toml memory 区新增设备×stream×context×缓存策略矩阵（UFS/GPU/display/USB），标明 owner 与验证级别 | `porting-record.py check` exit 0 | 全部 source-only，无设备 stream/context 验证；未启用 native-ufs-smmu=1 |

---

## item 18.1 porting.toml / 记录区（R1、R2、R3、R4、R5、B1、B3、R6）

### 做了什么

1. **补齐 6 个所选组件的记录区域（R1）**
   - `GopFramebuffer` → `display`；
   - `Adreno650`、`AdrenoPM4`、`AdrenoFirmware` → `gpu`；
   - `ArmSmmu4K` → `memory`；
   - `RamBlock` → `storage`。
   现在 `board.toml` 的 15 个 `components.include` 全部被某个 `[[area]].components` 覆盖。
2. **记录与配置对齐（R2、R3、R4、R5）**
   - `configuration`：改为 15 个所选组件；`CONFIG_XNU_NATIVE_UFS` / `CONFIG_XNU_NATIVE_ADRENO` 由“unset”改为按 `configs/instantnoodlep_defconfig:17-18` 的 `y`；completion 的组件数由 9 改为 15；limits 删除“只有五个基线组件”。
   - `display`：`components` 由 `[]` 改为 `["GopFramebuffer"]`；`paths` 删除不存在的 `package/AppleARMBacklight.cpp`、`package/GeniI2c*`、`package/*Display*`，改为真实存在的 `scripts/LegacyDisplayProbe.cpp`、`scripts/KonaBacklight.cpp`、`scripts/build-gop-legacy-display.py`；limits 明确默认配方不含 `NativeGOPPresenter.cpp`、backlight `transport=absent`。
   - `input`：`planned` → `implemented`（`drivers/In2020Input/TouchDiag.c` 经 `scripts/build-in2020-input.py` 编入并 force-load）；limits 写清只有 DT/TLMM 探针，没有 I2C/HID。
   - `gpu`：`planned` → `implemented`；`components` 补 `Adreno650/AdrenoPM4/AdrenoFirmware`；`paths`/`evidence` 指向 `drivers/Adreno650/**`、`package/GpuProbe.cpp`、`package/GpuFirmwareA650.c`；limits 写清无 Metal、无官方 Adreno740。
   - `storage`：补 `RamBlock`；删除“UFS 驱动和 SMMU 接管在外部 sm8250 feed”的错误说法，改记为“本仓 `drivers/KonaUfs` 是官方 `ShengUfs` 的 SM8250 派生（运行时类 `NativeUfs`）”。
   - `memory`：补 `ArmSmmu4K`；把 `owned_memory_size` 的旧值 `0x10000000`（256 MiB）改为与 `board.toml:187` 一致的 `0x100000000`（4 GiB），并记录 SMMU 所有权矩阵仍缺失（留给 18.5）。
3. **非法 pin（B1、R6）**
   - `KonaUfs`：`revision = "3e420bb"` → `c68e66d7e822bad8bbd0ba03b136166d2f12adf2`，`repository_id = 0` → `1489948125`；`source_files` 与 `board_dependencies` 按上游 `a0d7fb4` 修正为完整的 12 个源文件和“physical UFS DMA / optional bypass context”描述。
   - 恢复官方检查器的组件校验：`catalog_entries()`、`selected_components()`、`check_catalog_entries()`、`verify_catalog_revisions()` 与 `--verify-components`（框架 `48187b9`），并恢复 `docs/porting/records.md` 的对应段落。
   - 该两处修复在框架 fork 的 `origin/main` 上已经存在（`a0d7fb4`、`48187b9`）。本次是把它们原样取回本地 `main` 工作树，不新造实现；设备仓的 `components.toml` 由框架仓维护，故不在设备仓重复。
4. **item 18 注释**：本文件即 18 的持续注释；`porting.toml` 的 `configuration.findings` 内也新增了一条 `Rectification item 18.1` 记录，写明做了什么、验证命令和结果。

### 验证命令与输出

```sh
# 设备仓：
cd /opt/UniXNU
python3 scripts/porting-record.py check --device /opt/in2020/ufs52b-dev
# 输出：
instantnoodlep: 14 structured areas checked
# exit 0

python3 scripts/porting-record.py check --device /opt/in2020/ufs52b-dev --verify-components
# 输出：
instantnoodlep: 14 structured areas checked, component revisions verified
# exit 0

python3 -m py_compile scripts/porting-record.py
# exit 0
```

说明：`--verify-components` 会逐个调 `https://api.github.com/repos/<slug>/commits/<revision>`；本机网络可达，15 个所选组件（含 40 位 pin 的 `KonaUfs`）全部通过。

### 最小 diff 摘要

设备仓（本项提交）：

| 文件 | 改动 |
| --- | --- |
| `porting.toml` | configuration/memory/storage/display/input/gpu 六个 area 的 components、paths、status、limits、findings、evidence 对齐；新增 `Rectification item 18.1` 记录 |
| `docs/rectification-log.md` | 本文件（item 18 持续记录） |

框架 fork（`/opt/UniXNU`，本项提交）：

| 文件 | 改动 |
| --- | --- |
| `components.toml` | `KonaUfs` pin：`3e420bb`→`c68e66d7...`，`repository_id` 0→1489948125，`source_files`/`board_dependencies` 按 `a0d7fb4` 修正；同时把本仓已存在但未提交的 `Adreno650` 目录条目一并纳入提交，使该提交可被还原的检查器解析 |
| `scripts/porting-record.py` | 恢复 `catalog_entries`/`selected_components`/`check_catalog_entries`/`verify_catalog_revisions` 与 `--verify-components`（`48187b9`） |
| `docs/porting/records.md` | 恢复 `--verify-components` 命令与“组件 pin 校验”段落（`48187b9`） |

### 剩余偏差

- 记录检查只能证明结构、覆盖和证据自洽，不能证明设备可用；`display`/`input`/`gpu` 仍然只有 source/host 证据，没有 `device-verified`。
- 框架 fork 的 `docs/zh/porting/records.md`、`docs/zh/reference/configuration.md` 未同步英文新增段落；这是 zh 翻译的既有缺口，不是本次删除，按上游做法只恢复英文。
- 报告中的 R7（官方设备页来源）、R9（输出布局）、R10（security_bypass）、B9（`package/Kit.toml` 悬空路径）等不在 18.1 范围，仍按报告后续项处理。

---

## E1 构建输入落到 unixnu.local.toml（高）

### 做了什么

- 从 `unixnu.example.toml` 新建 `/opt/UniXNU/unixnu.local.toml`（`.gitignore:52`，本地安装状态）：`device=/opt/in2020/ufs52b-dev`、`uefi=/opt/in2020/uefi-instantnoodlep`、`fd=/opt/in2020/uefi-build/.../SILICIUM_UEFI.fd`、`dtb=/opt/in2020/data/partitions/fdt.dtb`、`trust_cache=/opt/in2020/boot/ufs50-trustcache.v2`、`data_ramdisk=/opt/in2020/payload/data.dbr`、`unique_chip_id=a6cefefc`、`jobs=6`、`target=DEBUG`。
- `scripts/unixnu/config.py`：`load_build_options()` 先读 `unixnu.local.toml` 作为基础输入，再把 `--config FILE` 作为单层 overlay 叠加（同名路径/`kernel_args` 后者覆盖前者）；没有 local 文件时保持旧的“单文件即全部输入”行为；命令行与环境变量始终优先。
- `scripts/unixnu/cli.py`：`status --json` 增加 `build_overlay`，人读输出增加 `overlay` 行。
- `docs/reference/configuration.md`：更新为“local.toml 基础 + `--config` 单层 overlay”的语义。

### 验证命令与输出

```sh
cd /opt/UniXNU
./unixnu status --json -D /opt/in2020/ufs52b-dev --out /opt/in2020/out-item18-default
# build_config= /opt/UniXNU/unixnu.local.toml ; build_overlay= None

./unixnu status --json -D /opt/in2020/ufs52b-dev \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-item18-default
# build_config= /opt/UniXNU/unixnu.local.toml
# build_overlay= /opt/in2020/ufs52b-dev/configs/diagnostic.toml
```

commit：框架仓 `1f8a55e`（`build: layer local inputs and one diagnostic overlay (item 18/E1)`）。

### 剩余偏差

- `UNIXNU_DIAGNOSTIC_AMFI`、`XNU_NATIVE_PAN` 仍是构建期 env 开关；本轮未把它们并入 overlay（属于诊断构建开关，不是路径输入）。下一轮可加 `[build] diagnostic_amfi = true` 并让 `kernel.py` 读取。
- 历史 `build-ufs*.sh` 保留不动；后续构建统一用 `unixnu.local.toml` + 一个 `--config configs/diagnostic.toml`。

## E2 porting.toml 组件区域（高，已并入 18.1）

- 与 18.1 合并：15 个所选组件全部有 `[[area]]` 归属，display 填 `GopFramebuffer`，input/gpu 状态按编入实况改为 `implemented`。
- 验收：`python3 /opt/UniXNU/scripts/porting-record.py check --device /opt/in2020/ufs52b-dev` 输出不含 `components without an area`（实测 `14 structured areas checked`，exit 0）。
- commit：设备仓 `3155168`；框架仓 `58fa196`。

## E3 安全开关/板级参数出正式集（高）

### 做了什么

- `board.toml` 正式 `kernel_args` 改为 10 项：`-v debug=0x14e boot-progress=1 -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 smp=1 armcpu-spi-ipi=1`。去掉 `kona-publish-reverse=1`、`cpumask=0xff`、`armcpu-self-ipi=1`、`build-tag=in2020`；`armcpu-spi-ipi` 用官方名保留。
- 4 个安全开关（`amfi_get_out_of_my_way`、`kona-allow-unverified`、`kona-cs-attach-nocheck`、`cs_debug`）只在 `configs/diagnostic.toml`；正式行不含。
- `porting.toml` diagnostics 区新增 E3 记录：写明移除项、风险（8 核/IPI、SystemOS 发布顺序可能仍需旧参数）和删除条件；`packaging`/`configuration`/`PAYLOAD-INPUTS.md` 的正式参数段同步。
- 说明：`docs/boot-ufs*.md` 是历史轮次报告，保留当时实际参数，不回写；当前权威记录是 `board.toml` + `porting.toml` + `PAYLOAD-INPUTS.md`。

### 验证命令与输出

```sh
cd /opt/in2020/ufs52b-dev
grep -n 'kernel_args' board.toml
# 167: kernel_args = ["-v", "debug=0x14e", "boot-progress=1", ... "smp=1", "armcpu-spi-ipi=1"]
# 正式行无 amfi/kona-allow-unverified/kona-cs-attach-nocheck/cs_debug，
# 也无 kona-publish-reverse/cpumask/armcpu-self-ipi/build-tag
python3 /opt/UniXNU/scripts/porting-record.py check --device .
# instantnoodlep: 14 structured areas checked (exit 0)
```

### 剩余偏差

- 未上机；E3 的代价（8 核、IPI、发布顺序）只登记未验证。若正式启动退化，按 diagnostics 的删除条件回退，而不是把开关静默放回正式行。

---

## item 18.2 NativeGOPPresenter 默认构建（D1）

### 做了什么

- `scripts/build-gop-legacy-display.py`：把 presenter 编译块从 `if OFFICIAL:` 移出，默认无条件编译 `drivers/GopFramebuffer/NativeGOPPresenter.cpp` 和 `NativeGOPWire.h`，用 `llvm-objcopy` 去掉 `__mod_init_func` 后归档为 `NativeGOPPresenter.late.o`。
- `build-report.json` 增加 `presenter_in_default_recipe = true`、`presenter_object`，并把 presenter/wire 的源哈希写进 `source_sha256`。
- 不再依赖 `KONA_OFFICIAL_DISPLAY=1`；ufs133 官方基线仍显式设置该变量来选择官方源改写，不再是隐式默认。

### 验证命令与输出

```sh
cd /opt/in2020/ufs52b-dev
# 默认构建：无 KONA_*，unixnu.local.toml + 一个 --config diagnostic.toml
/opt/in2020/build-lock.sh /opt/UniXNU kernel -D /opt/in2020/ufs52b-dev \
  --os ios-16.5-20F66 --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-item18-default
# BUILD_EXIT=0 ; kernel.macho 56,639,488 B sha256 fd062b612bbac05edb3ba52e6712fac80c35fb846365e9b6405323f80cf00f31

ar t /opt/in2020/out-item18-default/instantnoodlep/ios-16.5-20F66/instantnoodlep/tree/build/native-legacy-display/libNativeLegacyDisplay.late.a
# NativeLegacyDisplay.late.o
# LegacyDisplayProbe.o
# DisplayTimingProbe.o
# original-bindings.o
# NativeGOPPresenter.late.o

# ufs133 官方显示基线（显式开关）
env KONA_OFFICIAL_DISPLAY=1 XNU_NATIVE_PAN=1 UNIXNU_DIAGNOSTIC_AMFI=1 JOBS=6 \
  /opt/in2020/build-lock.sh /opt/UniXNU kernel -D /opt/in2020/ufs52b-dev \
  --os ios-16.5-20F66 --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml \
  --out /opt/in2020/out-ufs52y
# BUILD_EXIT=0 ; kernel.macho sha256 3030d0e5a357a56edf34ccb91b61e7a6e1ac8c12efef6af98a9aa4b29bfe8aba
```

提交：设备仓 `73efc3d`；展示的 presenter 代码来自框架 GopFramebuffer 组件，未在本仓复制。

### 剩余偏差

- 只验证了编译/归档与链接：presenter 的运行时创建（GPU hand-off、surface 交换）没有上机证据，仍由 item 18.5/D6 跟踪。

## item 18.3 / E5 DisplayTimingProbe（D2）

### 做了什么

- 新增 `package/DisplayTimingProbe.cpp`，按官方 `package/DisplayTimingProbe.cpp` 的契约实现 `dpu=1`：
  - 设备数据来自本板 `data/partitions/fdt.dtb` 的 `qcom,mdss_mdp@ae00000`（`reg` 0xae00000+0x84208、`qcom,sde-off` 0x1000、`qcom,sde-intf-off` 0x6b000/0x6b800）；
  - 寄存器偏移用 SM8250/SDE 的 INTF 集合（`timing 0x000`、`config 0x004`、`hsync 0x008`、`vsync 0x00c`、`count enable 0x0a8`、`frame 0x0ac`、`line 0x0b0`、`status 0x26c`），不套用 SM8550 的 DPU 9.2 偏移；
  - 线程在启动后 15 s 映射 MDP 块，读 DSI0/DSI1 的 timing/frame/line 计数器，1 s 后复读，按 line 计数回绕给出帧周期，并打印 `kona-dpu: interface 0 counted ... Hz`；
  - `dpu=2/3` 需要 VIG/CTL 管线偏移，本板 DT 未发布（SM8550 catalog 才有），故不猜偏移，记录 not-ported。
- `build-gop-legacy-display.py` 在默认归档中编译 `package/DisplayTimingProbe.cpp`（源哈希键为 `build/native-legacy-display/DisplayTimingProbe.cpp`，路径存在且与设备源一致）。
- `LegacyDisplayProbe.cpp` 的 `native_legacy_display_probe()` 以 weak 符号调用 `kona_dpu_probe()`，缺省不解析 `dpu`，不影响正式启动。

### 验证命令与输出

```sh
T=/opt/in2020/out-item18-default/instantnoodlep/ios-16.5-20F66/instantnoodlep/tree
ar t $T/build/native-legacy-display/libNativeLegacyDisplay.late.a
# ... DisplayTimingProbe.o ...
python3 -c 'import json;d=json.load(open("'$T'/build/native-legacy-display/build-report.json"));\
print([k for k in d["source_sha256"] if "DisplayTiming" in k])'
# ['build/native-legacy-display/DisplayTimingProbe.cpp']
```

默认 kernel build 与 ufs133 基线均 exit 0（见 18.2）。提交：设备仓 `087d9d3`。

### 剩余偏差

- `dpu=1` 的硬件读数未上机验证；`dpu=2/3`（VIG/CTL 快照、flush latch 时间）标为 not-ported，替代判据是 18.2 的 presenter 交换完成计数 + `dpu=1` 的 frame/line 速率；取得设备日志后才能升级为 device-verified。

## E4 defconfig 单一来源 + A650 命名

- `.config` 只由 `unixnu defconfig instantnoodlep_defconfig` 生成，构建日志有 `configuration instantnoodlep_defconfig -> .../.config`；`git status` 中没有 `.config`。
- `scripts/build-in2020-input.py` 从构建导出的 `UNIXNU_DEVICE` 找 `drivers/In2020Input`，修掉 fresh tree 缺板级驱动目录的 bug（这个问题在本轮 fresh build 首次暴露）。
- Adreno650 组件/构建输出改为 `build/adreno650/libAdreno650.a`，同时写一份同字节的 `build/adreno740/libAdreno740.a` 兼容别名；`components.toml` 用 `legacy_outputs` 声明别名。`CONFIG_XNU_NATIVE_ADRENO` 的内核路径仍读 A740 路径（官方接口名），不重复 force_load。
- `porting.toml` gpu 区登记 A650 名称、A740 兼容别名和 `os_abi` 差异（ipados-17.7.11-21H461 → ios-16.5-20F66）。

## E6 固件步骤

- bootimg 复用固定 FD `/opt/in2020/uefi-build/Build/instantnoodlepPkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd`，4,194,304 B，sha256 `b5ed8475c4d324e13a8a805d8725285a61eb54c57be567cf8c4f1c081b2c7b4b`。
- 来源 `/opt/in2020/uefi-instantnoodlep` @ `6d51b0a2fbb6e17ede87dec5d797b7b720bf6b5e`，生成命令 `./unixnu build firmware --uefi /opt/in2020/uefi-instantnoodlep`（EDK II RELEASE_CLANGPDB）。
- 本轮未重跑 firmware 构建；已把来源/命令/hash 写进 `porting.toml` packaging findings（commit `374dfa3`）。

## E8 输出布局

- 本地构建统一 `--out /opt/in2020/out-ufs52y`；官方布局对应 `out/<device>/<os>/<config>/`。
- boot 镜像在 `/opt/in2020/boot/`、EDK II 包在 `/opt/in2020/uefi-build/`，evidence 与轮次文档写绝对路径并注明与官方路径对应；commit `f1c7b18`。

## item 18.5 平台 DMA/SMMU 闭合（D7/D8）

- `porting.toml` memory 区新增 DMA/SMMU 所有权矩阵：UFS 无 apps-SMMU stream/context，走 firmware physical DMA（owner KonaUfs，`native-ufs-smmu=1` 未启用）；GPU 用 Adreno650 私有 `NativeAdrenoSmmu*`；display 无 stage-1 窗口、`dpu-scanout` 关闭；USB 由 QcomXnuUsbDebug 占用一个 apps-SMMU context/stream/ASID。
- 该矩阵与 UFS 主线不冲突：不改 `KonaUfs` 物理 DMA 路径，只把可选 SMMU 接管记为未启用/计划项。
- 验证：`python3 /opt/UniXNU/scripts/porting-record.py check --device /opt/in2020/ufs52b-dev` → `14 structured areas checked`（exit 0）。
- 剩余：没有设备 stream/context 实测；`ArmSmmu4K` 组件仍不是 UFS/display 的运行时 owner，需要设备日志才能升级。

## item 18.4 输入三层骨架（D5）

### 做了什么

- 新增 `drivers/In2020Input/GeniI2c.h/.c`：GENI I2C 传输状态机骨架（`geni_i2c_prepare`、`start_write/read`、`event/timeout`），日志标记 `geni-i2c:`；
- 新增 `drivers/In2020Input/S6SY791.h/.c`：S6SY791 报告解码骨架（长度/校验和/接触数），日志标记 `s6sy791:`；
- 新增 `drivers/In2020Input/NativeHidInput.c`：`native_hid_input_publish()` 与 `in2020_input_layers_probe()`，固定 ShengHidInput(8796 ABI) 方向，日志标记 `native-hid-input:`；
- `TouchDiag.c` 增加 `touch=4` 分支调用三层骨架；`build-in2020-input.py` 的 `SOURCES` 扩为 `TouchDiag.c + GeniI2c.c + S6SY791.c + NativeHidInput.c`，随默认内核 force_load。
- 传输、芯片识别/固件、HID 报告描述符与 IOHIDDevice 仍未实现，函数按“未实现”返回并打印原因。

### 验证命令与输出

```sh
cd /opt/in2020/out-item18-default/instantnoodlep/ios-16.5-20F66/instantnoodlep/tree
UNIXNU_DEVICE=/opt/in2020/ufs52b-dev python3 scripts/build-in2020-input.py
# In2020Input: 4 units, 35296 B archive, sha256 6bbee6e3929838a9c8a9cd91e0485d48015c439f4e1b126ddd1ee111840a61ff
ar t build/in2020-input/libIn2020Input.a
# TouchDiag.o  GeniI2c.o  S6SY791.o  NativeHidInput.o
strings build/in2020-input/libIn2020Input.a | grep -E "geni-i2c|s6sy791|native-hid-input|layers="
# geni-i2c: prepare ... / s6sy791: report frame ... / native-hid-input: publish ... / in2020-input: layers=...
```

全量 `./unixnu build kernel` 验证补丁集成（见提交说明）。

### 剩余偏差

- 只有可本地构建的骨架，没有 I2C 传输、S6SY791 固件/坐标、HID 报告或按键；离 D5 的“三层可用”还有 GENI 引擎时钟/固件交接、TLMM 中断路由和 IOHIDDevice 注册三块工作，需上机日志。

## ufs138 正式验证镜像（E3 证据）

- 配方 `scripts/build-ufs138.sh`：正式参数（10 项）、无安全/诊断开关、无 `KONA_*`/`XNU_*`/`UNIXNU_DIAGNOSTIC_AMFI`/`UNIXNU_UNIQUE_CHIP_ID` 环境，输入全部来自 `unixnu.local.toml`。
- 本地构建 `kernel`/`payload`/`bootimg` 全部 exit 0；`git status --porcelain` 构建前后均为空。
- md5：kernel `ba5c133c788f51166bdd093da4664928`（56,635,392 B）；payload `2df701d46f134dc47dfceb90e5ed357d`（128 MiB）；boot-ufs138 `7ab4fade8f282120fc1bddd161eb21b4`（139,321,344 B）；FD `90043951faa74391714b7d4a69bb3c3f`。
- 8 核上机判据与风险见 `docs/boot-ufs138.md`：cpu0..7 必须在 rootauth panic 前进入检查点，跨核 IPI 经 `armcpu-spi-ipi=1`（SPI 1008..1015）送达；只有 cpu0 即 E3 失败，回退 `cpumask=0xff`/`armcpu-self-ipi=1` 必须走显式标定。

## ufs138 实机 panic 与 ufs139 诊断镜像（E3 后续）

- ufs138 实机：正式 10 项参数在未验证根卷上 panic 于 `bsd/vfs/vfs_syscalls.c:1509`
  `rootvp not authenticated after mounting`（disk5s1 Root Volume，root hash required）。结论：
  VerifiedRoot 落地前，bring-up 镜像必须带 4 个安全开关；已写入 `porting.toml` diagnostics
  与 `docs/boot-ufs138.md`，commit `ae40aa3`。
- ufs139：同一正式参数 + 仅 4 个开关（`configs/ufs139-sec.toml`），构建 kernel/payload/bootimg
  均 exit 0；md5 kernel `b15f6484…`、payload `a8cf2f79…`、boot-ufs139 `061df4ee…`、FD `90043951…`；
  `git status --porcelain` 构建前后为空。8 核判据与风险见 `docs/boot-ufs139.md`，commit 见本轮。
- 删除条件：VerifiedRoot 落地、同一正式镜像无需 4 开关即可到 launchd，删除 overlay 与这些记录。

## ufs139 8 核结果与 ufs140（E3 后续 2）

- ufs139 实机：**8 核通过**（`kona cpu: cpus=8 avail=8 run=7` 多次，
  `smp=1 armcpu-spi-ipi=1`），E3 移除 `cpumask=0xff`/`armcpu-self-ipi=1` 后 8 核仍全部起来。
  随后 panic `AMFI: No PMGR?`（`@<fffffff0040619c4>:152`，`boottask=0`），原因 E3 同时移除
  `kona-publish-reverse=1` 导致 ADT 发布顺序变化、AMFI 早于 PMGR；该开关登记为当前必需的
  板级/顺序开关（commit `f76694b`），删除条件已写入 diagnostics。
- ufs140：ufs138 正式 10 项 + 4 安全开关 + `kona-publish-reverse=1`（`configs/ufs140-sec.toml`），
  本地 kernel/payload/bootimg 均 exit 0；md5 kernel `8bde1730…`、payload `0529e58f…`、
  boot-ufs140 `d97c1249…`、FD `90043951…`；`git status --porcelain` 构建前后为空。
- 上机判据见 `docs/boot-ufs140.md`：cpus=8/avail=8/run=7、boot task、panic=0、用户态正常；
  失败则按 AMFI/PMGR 日志继续定位。

## ufs140 实机结果与 ufs141（E3 后续 3）

- ufs140 实机：8 核仍**通过**（`kona cpu: cpus=8 avail=8 run=7` 多次），但
  `AMFI: No PMGR?` panic 未消失（`@<fffffff0040619c4>:152`，`boottask=0`）。对比可工作的
  ufs136 完整参数，正式集还少了 `kona-skip-ignition=1`（`kern_newsysctl.c` 解析，
  跳过 owner/AMFI 前的 ignition blob，疑为 No PMGR 直接原因）与 `serial=3`
  （`osfmk/arm/arm_init.c` 解析，`SERIALMODE_OUTPUT|SERIALMODE_INPUT`，我们的串口控制台）；
  两项用途与删除条件已写入 `porting.toml` diagnostics（commit `d9e4640`）。
- ufs141：ufs138 正式 10 项 + 7 个诊断开关（`configs/ufs141-sec.toml`：4 安全开关 +
  `kona-publish-reverse=1` + `kona-skip-ignition=1` + `serial=3`），本地
  kernel/payload/bootimg 均 exit 0；md5 kernel `e2f09522…`、payload `438c4c9a…`、
  boot-ufs141 `8f2eb595…`、FD `90043951…`；`git status --porcelain` 构建前后为空。
- 上机判据见 `docs/boot-ufs141.md`：panic=0 且 `AMFI: No PMGR?` 消失、boot task 出现、
  cpus=8/avail=8/run=7、用户态正常；若仍 panic，给出 panic 行与完整参数对比，不再盲加开关。

## ufs141 实机结果与 ufs142（E3 后续 4）

- ufs141 实机：8 核全起（`kona cpu: cpus=8 avail=8 run=7`）、boot task 到
  init-with-data-volume，但随后仍 panic `AMFI: No PMGR?`（`@<fffffff0040619c4>:152`）。
  定位：panic 来自 AMFI ConfigurationSettings 初始化；`scripts/patch-amfi-skip-init.py`
  可把 VA `0xFFFFFFF004935914` 的 `0x9400634B` 改成 `0x17FFFFD6`（跳回 epilogue），
  但 `scripts/build-ufs141.sh` 没有调用它，ufs141 是未打补丁的 AMFI。
- ufs142：与 ufs141 的 17 项参数完全一致，仅在 kernel 构建后调用该补丁（先 dry-run
  强制校验 `-> 0x17ffffd6`）。本地 kernel/payload/bootimg 均 exit 0；md5 kernel
  `6a887866…`、payload `c042e4a5…`、boot-ufs142 `b0f92157…`、FD `90043951…`；
  打完补丁再 dry-run 输出 `already patched at 0x1adc914 (0x17ffffd6)`；
  `git status --porcelain` 构建前为空，构建后仅新增 config/script（提交后为空）。
- 上机判据见 `docs/boot-ufs142.md`：panic=0 且 `AMFI: No PMGR?` 消失、boot task 出现、
  cpus=8/avail=8/run=7、用户态正常；若仍 panic，给出 panic 行与完整参数对比，不再盲加开关。
- 官方替代路线（`XNU_SHENG_PMGR` + ShengPlatformPower + `early_security_init` +
  VerifiedRoot）的只读审计与最小修复计划见 `docs/amfi-official-audit.md`。

## ufs142 实机结果（E3 后续 5）

- ufs142 实机（镜像 md5 `b0f92157d38f05b1ad0849bce2d866a1`）：**panic=0**，
  `AMFI: No PMGR?`（`@<fffffff0040619c4>:152`）不再出现；boot task **44 个**，最后到
  `launchd_cache_loader`；`kona cpu: cpus=8 avail=8 run=7`；用户态 backboardd（pid=55）
  在 t=120 仍存活（threads=3，`mach_msg` 等待），SpringBoard 在 120 s 窗口内未退出。
- 结论：`patch-amfi-skip-init.py` 的诊断旁路在实机成立，但 AMFI 初始化是被跳过而非满足，
  ufs142 仍只用于 bring-up。正式替代（`XNU_SHENG_PMGR` + ShengPlatformPower）的只读审计、
  三栏结论与 ufs143 落地清单见 `docs/amfi-official-audit.md`。
