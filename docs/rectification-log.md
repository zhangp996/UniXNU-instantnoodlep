# 一致性整改记录（item 18）

依据：`docs/conformance-report.md`。审计基线：设备仓 `678dea3`（`ufs52b-dev`），框架 fork `/opt/UniXNU` `8dfbd22`。
约束：只做本地构建/检查，不刷机；每项独立提交，提交信息标注 `conformance-report` 的偏离项编号。

## item 18 注释

| 子项 | 做了什么 | 验证命令与结果 | 剩余偏差 |
| --- | --- | --- | --- |
| 18.1 porting.toml / 记录区 | 15 个所选组件全部补区域；修正 display/input/gpu/storage/memory/configuration 的状态、组件、路径、limits；KonaUfs 非法 pin 改为 40 位已发布 commit；恢复 `--verify-components` 与官方文档段落 | `porting-record.py check --device /opt/in2020/ufs52b-dev` → `14 structured areas checked`，exit 0；加 `--verify-components` → `component revisions verified`，exit 0 | display/input/gpu 仍无 device 证据；zh 文档未同步英文段 |
| E1 构建输入落 local.toml | 新建 `unixnu.local.toml`；`config.py` 支持 `unixnu.local.toml` 基础 + `--config` 单层 overlay；`status --json` 输出 `build_config`/`build_overlay` | `unixnu status --json` → `build_config=/opt/UniXNU/unixnu.local.toml`；加 `--config configs/diagnostic.toml` → `build_overlay=...diagnostic.toml` | `UNIXNU_DIAGNOSTIC_AMFI` 与 `XNU_NATIVE_PAN` 仍是诊断构建 env，尚未并入 overlay |
| E2 porting.toml 组件区域 | 与 18.1 合并完成 | 同 18.1 | 同 18.1 |
| E3 安全/板级参数出正式集 | 正式 `kernel_args` 去掉 `kona-publish-reverse=1`、`cpumask=0xff`、`armcpu-self-ipi=1`、`build-tag=in2020`；安全开关只在 `configs/diagnostic.toml`；风险与删除条件写入 diagnostics | `grep -n 'kernel_args' board.toml` → 正式行 10 项且无上述参数 | 无设备验证；风险已登记 |
| 18.2 NativeGOPresenter 默认构建（D1） | 未开始 | — | 默认配方仍不编译 presenter |
| 18.3 DisplayTimingProbe（D2） | 未开始 | — | 官方要求的时序探针仍缺失 |
| 18.4 输入三层（D5） | 未开始 | — | 只有 TouchDiag stage1/2 探针 |
| 18.5 平台 DMA/SMMU 闭合（D7/D8） | 未开始 | — | 无设备×stream×context×缓存策略矩阵 |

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

