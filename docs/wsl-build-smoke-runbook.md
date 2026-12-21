# UniXNU-instantnoodlep WSL 构建冒烟 Runbook（测试视角）

> 适用范围：`zhangp996/UniXNU-instantnoodlep`（OnePlus 8 Pro / IN2020，SM8250，arm64），在 WSL（glibc Linux）上做构建冒烟，并在 macOS / GitHub macOS runner 上补齐 WSL 无法执行的镜像工具步骤。
>
> 本文是测试手册，不是实测报告。编写时只做了仓库静态核对（`board.toml`、`scripts/`、`docs/`、`.github/workflows/` 与 UniXNU 主仓脚本），**未执行 WSL 构建、QEMU 启动或真机操作**；文中“预期产物”和“失败分支”来自源码与仓库记录，不是本次运行结果。实测时请按第 5 节记录实际结果与未覆盖项。

---

## 0. 先核对：仓库实际状态与任务前提的差异

### 0.1 核对结论

| 项目 | 仓库实际内容 | 对冒烟的影响 |
| --- | --- | --- |
| 设备仓库 | `UniXNU-instantnoodlep`（`board.toml` 的 `[board] name = "instantnoodlep"`） | 与模板仓 `UniXNU-instantnoodlep` 的 `example` 拒绝逻辑无关：`board.toml` 未设置 `example = true`，`schema_version = 2`，`refuse_example()` 不会触发 |
| SoC | `soc = "SM8250"`，`soc_source = "sm8250"` | 共享 SoC 来自本地兄弟目录 `../UniXNU-sm8250-common`（`feeds.toml` 的 `local` 条目），**不是**已发布 git commit；`status` 会标记为本地未固定源 |
| OS profile | `os_profile = "ios-16.5-20F66"`；`porting.toml` 的 `device.os_profile` 也是 `ios-16.5-20F66`；`[package.defconfig]` 只映射 `"ios-16.5-20F66" = "instantnoodlep_defconfig"` | 当前仓库的实际门禁目标是 **iOS 16.5 / 20F66**，不是 `ipados-17.7.11-21H461` |
| 架构 | `profiles/os/ios-16.5-20F66` 由 UniXNU 主仓解析，`arch = arm64` | 与任务描述的 `arm64` 一致 |
| README | `README.md` 仍保留模板文案（“Device template … SM8550 and iPadOS 17.7.11”）；`porting.toml` 的 `findings` 明确记录此前模板身份是 `SM8550 / ipados-17.7.11-21H461`，后来已改为当前身份 | **不要按 README 推断目标 OS**；以 `board.toml`、`porting.toml` 和主仓 `profiles/os/` 为准 |
| `scripts/` | 有 `scripts/package.sh`（与主仓 `templates/package.sh` 同构的 17 行包装器）、`scripts/patch-amfi-skip-init.py`、`scripts/prepare-data-seed-ci.py` | 不存在“没有 package.sh”的情况；但 `package.sh` 依赖精确的兄弟目录名 `../UniXNU` |
| `package/` | 只有 `package/.gitkeep` | 板级 package 为空；`[board] kit = "instantnoodlep"` 对应的 `tree/kits/instantnoodlep` 目前没有额外板级文件 |
| `smoke.sh` | 设备仓库**没有** `smoke.sh`；主仓有 `package/Scripts/smoke.sh` | 只能从 UniXNU 主仓运行通用 UEFI/package 的 QEMU 冒烟，不能把它当成板级 `boot.img` 冒烟 |
| `docs/` | 设备仓库只有 `docs/process.md`、`docs/security-bringup.md`、`docs/usb-debug.md`、`docs/evidence/usb-debug/*` 与 `docs-audit/remediation.md`；没有设备级中文构建文档 | 构建主线参考 UniXNU 主仓 `docs/zh/building.md`（与 `https://unixnu.com/zh/building` 对应）及 `docs/zh/guide/requirements.md`、`docs/zh/porting/bring-up.md`、`docs/zh/reference/qemu.md` |
| 设备仓库 CI | `.github/workflows/package.yml`（`macos-26`）、`data-seed.yml`（`macos-26`）、`porting-record.yml`（`ubuntu-latest`） | 设备仓库没有 `macos.yml`；macOS 专属构建走 `package.yml` / `data-seed.yml`，记录检查走 `porting-record.yml` |

### 0.2 关于 `ipados-17.7.11` 的重要差异

任务描述写的是“SM8250，ipados-17.7.11，arm64”，但本仓库快照实际是：

- `board.toml`：`os_profile = "ios-16.5-20F66"`；
- `porting.toml`：`device.os_profile = "ios-16.5-20F66"`；
- 设备仓库 `os-profiles/` 只有 `ios-16.5-20F66`（且其 `README.md` 明确说明这是**非构建输入快照**，权威 profile 在 UniXNU 主仓 `profiles/os/ios-16.5-20F66/`）；
- 主仓 `profiles/os/` 同时存在 `ipados-17.7.11-21H461`，但本仓库的 `[payload] trust_cache_sha256`、`[payload.adt] root_match_volume_uuid`、ADT 身份、`[os_overrides]`、`[package.defconfig]` 都按 iOS 16.5 编写；`components.toml` 中 `KonaUfs`、`QcomXnuUsbDebug` 的 `os_abi` 也是 `ios-16.5-20F66`。

因此：

- 本手册所有门禁命令使用 `--os ios-16.5-20F66`（也是不传 `--os` 时的默认值）。
- **不要把 `--os ipados-17.7.11-21H461` 当作本仓库当前可用的冒烟门禁**：它不会自动把 `board.toml` 的信任缓存哈希、根卷 UUID、ADT 身份、内核参数、defconfig 和 prelink 配置切换到 17.7.11；需要先完成板级迁移（`board.toml` 的 `os_profile`、`[package.defconfig]`、`[os_overrides]`、`porting.toml` 身份、profile 对应的 trust/root/ABI 输入），这超出本次“只输出手册、不改代码”的范围。
- 如果后续确实要支持 `ipados-17.7.11`，应另起迁移任务，并在记录中注明这是新目标，不复用本文的 iOS 16.5 产物哈希。

### 0.3 已发现的约定缺口与替代路径

| 缺口/偏差 | 证据 | 替代路径 / 测试处理 |
| --- | --- | --- |
| `board.toml` 没有 `[bootimg] dtb` | `board.toml` 只有 `[bootimg.image]`；`scripts/unixnu/cli.py` 的 `cmd_bootimg` 在未传 `--dtb` 且无 `UNIXNU_DTB` 时取 `board['bootimg'].get('dtb')` 为 `None`，随后 `bootimg.build()` 报 `device tree (--dtb) not found: None` | 手动 `unixnu bootimg --dtb ...`，或导出 `UNIXNU_DTB=<编译好的 hardware.dtb>`；`package.sh` 的 `release` 会清空 `args.dtb` 且公共参数没有 `--dtb`，因此单命令路径也必须用 `UNIXNU_DTB` 环境变量 |
| `scripts/package.sh` 的 `[package] unixnu = "../UniXNU"` | 设备仓 `board.toml`；云端快照目录名是 `UniXNU-uz2zs0lc` 等随机名 | WSL 上必须把主仓目录命名为 `../UniXNU`（相对设备仓），或建立同名符号链接；SoC 也必须命名为 `../UniXNU-sm8250-common` |
| `board.toml [payload.adt] unique_chip_id = "required"` | `payload.py` 在缺少 `--unique-chip-id`/`UNIXNU_UNIQUE_CHIP_ID` 时拒绝 | 本地通过环境变量或 `unixnu.local.toml` 提供 `<seed>`；CI 只从仓库 secret `UNIXNU_UNIQUE_CHIP_ID` 读取。**不要把 seed 明文写进提交、日志或测试记录** |
| seed 值在仓库文档/注释中出现了字面量 | `README.md`、`board.toml` 注释、`os-profiles/ios-16.5-20F66/PAYLOAD-INPUTS.md`、`.github/workflows/package.yml` 注释中有 `a6cefefc` 字面值 | 这是与团队“平台种子不入库”规则冲突的风险项；本次不改代码，只在测试记录中记录“待维护者清理/轮换”，手册统一用 `<seed>` 占位 |
| `--skip-setup` 在本板不可直接使用 | `payload.py` 要求 `board.toml [payload] skip_setup_tool`，本仓库 `board.toml` 没有该键；`os-profiles/.../profile.toml` 的 `[payload.runtime] skip_setup = false` | 不要对 `unixnu build payload` 传 `--skip-setup`（会报 `board.toml [payload] has no skip_setup_tool`）。若需要跳过 Setup，在 macOS 生成 seed 时用主仓 `scripts/make-data-seed.py ... --skip-setup`，或由维护者补 `board.toml` 字段后再测 |
| Data seed 生成需要 macOS | `scripts/build-boot-runtime.py` 的 `os_mount()` 调用 `hdiutil`；`scripts/make-data-seed.py` 调用 `hdiutil`/`diskutil`；`scripts/prepare-data-seed-ci.py` 调用 `hdiutil`/`seed-data-grow.py`；`payload.py` 的 `skip_setup_seed()` 调用 `hdiutil` | WSL 只复用已有 `data.dbr`；首次生成/扩容/`--skip-setup` 放到 macOS 或 `.github/workflows/data-seed.yml`（macos-26）。`data-seed.yml` 的 `gib` 输入默认 `100`，而权威 profile 和已交付 seed 是 8 GiB，触发时显式填 `gib=8` |
| 多模块 `owner-trust.bundle` 与当前 payload 解析器不匹配 | `runtime.prepare()` 会通过 `build-boot-runtime.py` 生成含 `StaticTrustCache` + `Cryptex1,SystemTrustCache` 两模块的 bundle；但 `payload.py` 的 `fileset_trustcache()` 只接受 IMG4 包装或原始单个 Apple v2 cache（合成两模块 bundle 会报 `trust cache v2 entry count ... does not match ... bytes`） | WSL 冒烟时显式传 `--trust-cache <单个 IMG4/raw v2 trust cache>`，且其 sha256 必须在 `board.toml [payload] trust_cache_sha256` 列表中（例如从 `ipsw fetch` 解出的 `StaticTrustCache` 对应 `df0f60fd...`，或原始 `trst` 对应 `a05cfb08...`）；不要省略 `--trust-cache` 让 runtime 生成多模块 bundle，除非先在目标版本确认解析器支持 |
| 设备仓 `proprietary-files.txt` 仍是空模板注释 | `proprietary-files.txt` 只有 `# Required firmware inputs...` 注释 | 不影响 `firmware` 构建本身（固件输入来自外部 Mu-Silicium checkout），但记录不完整；测试记录中标注“固件输入清单未填写”，按 `porting.toml` 的 firmware 区要求补齐 |
| 主仓当前快照存在已知构建阻断 | `docs-audit/remediation.md` §12 记录：`origin/main` 不能完成 `build kernel` + `build payload`；缺少 KonaUfs bindings 支持、`scripts/audit-storage-interface-static.py`、`build/storage-abi/interface-audit.json`，且缺少 `_sheng_pmgr_run`/PMGR 主线。当前主仓 `scripts/build-virtio-mmio-bindings.py` 的 `--component` choices 仍不含 `KonaUfs`，`scripts/audit-storage-interface-static.py` 与 `build/storage-abi/interface-audit.json` 不存在 | 这是**源码快照阻断**，不是 WSL 环境问题。WSL 冒烟若在 `component-KonaUfs` 或链接/`check_native_root` 处失败，按第 5 节记为“阻断（源码/输入缺失）”，不要改环境参数硬绕；解锁条件见 `docs-audit/remediation.md` §12 |
| 固件仓库子模块 | 当前云端 Mu-Silicium 快照的 `Binaries`、`Common/Mu`、`Common/Mu_OEM_Sample`、`Silicium-ACPI`、`Mu_Basecore` 均为空目录；`git submodule status` 显示未初始化 | WSL 上先执行 `git submodule update --init --recursive`（或让 `unixnu build firmware` 的 `[firmware] submodules` 自动初始化），并确保 `unixnu fetch` 已拉取 `edk2`（Mu_Basecore）及其子模块 |

---

## 1. 主机分工：WSL / macOS / GitHub runner

| 步骤 | WSL（Linux） | macOS | GitHub runner | 说明 |
| --- | --- | --- | --- | --- |
| 环境自检、`scripts/linux/setup-toolchain.py --check` | 可做 | 不适用 | Ubuntu runner 可做静态检查 | WSL 上 `unixnu` 会打印提示：内核使用 `scripts/linux/setup-toolchain.py` 的工具链，`--skip-setup` 和 seed 调整需要 macOS `hdiutil` |
| `unixnu fetch` / `ipsw fetch` | 可做 | 可做 | 可做 | 需要网络；`ipsw` 远程按成员 range 读取；`ipsw fetch OS` 才会解出 OS/SystemOS 磁盘镜像 |
| `defconfig` / `status` / 补丁解析 | 可做 | 可做 | 可做 | 纯配置/解析 |
| `scripts/package.sh --check` | 可做 | 可做 | Ubuntu runner 可做（`porting-record.yml` 不跑它；可手动跑） | 只跑 deps/preflight/patches，不构建；需要 `../UniXNU` 与 `../UniXNU-sm8250-common` |
| DTS 编译（`dtc`） | 可做 | 可做 | 可做 | `payload` 步骤也会编译 `out/.../device-tree/hardware.dtb` |
| `build kernel` | 可做（Linux 工具链） | 可做（Xcode） | 可做（`macos.yml` 仅主仓有；设备仓用 `package.yml`） | WSL 需先 `sudo scripts/linux/setup-toolchain.py`；本快照受第 0.3 节已知阻断影响 |
| `build package` | 可做 | 可做 | 可做 | 需要 edk2/Mu_Basecore 与 CLANGPDB 工具链（`clang`、`lld-link`、`llvm-lib`、`llvm-rc`） |
| `build firmware` | 可做 | 可做 | 可做 | 需要 Mu-Silicium checkout 及子模块；Linux 使用 CLANGPDB；输出 FD 必须精确等于 `[uefi_fd] size = 0x400000` |
| `build payload`（已有 seed + 单个 trust cache） | 可做 | 可做 | 可做 | 关键：传入 `--data-ramdisk` 和 `--trust-cache`，避免触发 `build-boot-runtime.py` 的 `hdiutil` 与多模块 trust bundle 解析 |
| `build payload --init-data` / 首次生成 Data seed | **不可做**（缺 `hdiutil`） | 可做 | 可做（`data-seed.yml` 或 `package.yml` 的 `init_data=true`） | `build-boot-runtime.py` 的 `os_mount()`、`make-data-seed.py`、`prepare-data-seed-ci.py` 依赖 macOS 镜像工具 |
| `build payload --skip-setup` | **不可做** | 受限于 `board.toml` 无 `skip_setup_tool`，当前也会拒绝 | 同左 | 用 `make-data-seed.py --skip-setup` 在 macOS 生成 seed，或先补板级字段（本次不改） |
| `seed-data-grow` / Data seed 扩容 | **不可做** | 可做 | 可做（`data-seed.yml` 的 `gib` 输入） | 需要 `hdiutil`/`diskutil` |
| AEA 解密 | 不可做 | 可做（macOS `aea`） | 可做 | 本 iOS 16.5 IPSW 的 profile 未要求 AEA；如换用其他 IPSW 需检查 |
| `bootimg` | 可做 | 可做 | 可做 | 需要 FD、`--dtb`/`UNIXNU_DTB`、payload；WSL 可用 |
| `smoke.sh`（QEMU + AAVMF） | 可做（装 `qemu-system-aarch64` + AAVMF） | 可做（`brew install qemu`） | 一般不在设备仓 CI 跑 | 只验证主仓 `package/` 的通用 UEFI 场景，不是板级 `boot.img` 或 XNU 启动 |
| `porting-record.py check` | 可做 | 可做 | 可做（`porting-record.yml` 在 Ubuntu 上跑） | `--verify-components` 需 GitHub API/网络 |
| 真机 `fastboot boot` / USB 日志 | WSL 可通过 USB 透传 `fastboot`（需配置 usbipd 等，非必然可用） | 可做 | 不适用 | 真机结果单列为“真机观察”，不能由主机/QEMU 结果替代 |

GitHub runner 说明：

- 设备仓 `.github/workflows/package.yml`：`runs-on: macos-26`，checkout `zhangp996/UniXNU`、`zhangp996/UniXNU-sm8250-common@in2020-ci`、`zhangp996/Mu-Silicium`（路径 `uefi-example`），安装 `dtc llvm lld cmake mtools ipsw`，校验 secret `UNIXNU_UNIQUE_CHIP_ID` 为 8 位十六进制，然后执行 `scripts/package.sh --os "${{ inputs.os }}" --uefi ../uefi-example`（`init_data` 为 true 时追加 `--init-data`）。**注意**：workflow 的 `os` 下拉包含 `17/26/27`，但本仓库当前只有 `ios-16.5-20F66` 的板级映射，不要选其他值做有效门禁。产物上传 1 天，下载后按注释删除运行（`gh run delete`）。
- 设备仓 `.github/workflows/data-seed.yml`：`runs-on: macos-26`，`sudo python3 device/scripts/prepare-data-seed-ci.py --unixnu UniXNU --gib <gib> --output $RUNNER_TEMP/data.dbr`，上传 `data.dbr`、`data.dbr.json`、`seed.log`；默认 `gib=100`，本板已交付 seed 是 8 GiB，需填 `8`。seed 是安装状态，下载保存，不要依赖 Actions 缓存。
- 设备仓 `.github/workflows/porting-record.yml`：`ubuntu-latest`，从 `zhangp996/UniXNU@main` 取 checker，执行 `python3 tools/scripts/porting-record.py check --device device --base "$BASE"`，并额外调用 GitHub API 校验所选组件 revision 存在。`docs/process.md` 说明使用 fork catalog 的原因：上游 `UniXNU/UniXNU` 的 `components.toml` 没有 `KonaUfs` / `QcomXnuUsbDebug` 条目。

---

## 2. 环境与目录准备（WSL）

### 2.1 目录布局（必须满足相对路径约定）

```text
~/unixnu/
  UniXNU/                    # zhangp996/UniXNU fork，含子模块
  UniXNU-instantnoodlep/     # 本设备仓库
  UniXNU-sm8250-common/      # SoC 仓库，feeds.toml 的 local = "../UniXNU-sm8250-common"
  uefi-instantnoodlep/       # Mu-Silicium checkout（board.toml [firmware] 指向它的路径）
  external/                  # 仓库外输入：IPSW、data.dbr、trust cache、DTB 等
```

- 建议放在 WSL 的 ext4 文件系统（例如 `~/unixnu`），不要放在 `/mnt/c`：避免权限、符号链接、性能和 `hdiutil` 无关的路径问题。
- `board.toml` 的 `[package] unixnu = "../UniXNU"` 与 `feeds.toml` 的 `local = "../UniXNU-sm8250-common"` 都按相对路径解析；云端快照的目录名（`UniXNU-uz2zs0lc`、`UniXNU-sm8250-common-emzm7h7a` 等）不能直接套用，需要在 WSL 上使用约定名或建同名符号链接。
- `uefi` 路径不在 `board.toml` 中固定，通过 `--uefi ../uefi-instantnoodlep`、`UNIXNU_UEFI` 或 `unixnu.local.toml` 提供。

### 2.2 克隆与本地配置

```sh
mkdir -p ~/unixnu && cd ~/unixnu
git clone --recurse-submodules https://github.com/zhangp996/UniXNU.git UniXNU
git clone --recurse-submodules https://github.com/zhangp996/UniXNU-instantnoodlep.git UniXNU-instantnoodlep
git clone --recurse-submodules https://github.com/zhangp996/UniXNU-sm8250-common.git UniXNU-sm8250-common
# Mu-Silicium：使用本板实际 checkout（仓库外）；若已有本地 checkout，复制/克隆到 ~/unixnu/uefi-instantnoodlep
git -C ~/unixnu/uefi-instantnoodlep submodule update --init --recursive
```

在 UniXNU 主仓创建被 Git 忽略的本地输入文件：

```sh
cd ~/unixnu/UniXNU
cp unixnu.example.toml unixnu.local.toml
$EDITOR unixnu.local.toml
```

`unixnu.local.toml` 的 `[build]` 至少填写：

```toml
[build]
device = "../UniXNU-instantnoodlep"
uefi = "../uefi-instantnoodlep"
dtb = "/home/<user>/unixnu/external/hardware.dtb"
data_ramdisk = "/home/<user>/unixnu/external/data.dbr"
unique_chip_id = "<8位十六进制平台种子>"
jobs = 8
target = "DEBUG"
```

- 不要把 `unixnu.local.toml`、`data.dbr`、IPSW、trust cache、`<seed>` 提交到任何仓库。
- 设备仓的 `local.toml`（由 `local.toml.example` 复制）只用于 `[local]` 模块目录覆盖（drivers/kits/...），与主仓 `unixnu.local.toml` 是两份不同文件，不要混淆。
- 如果只是做 `--check` 或 `fetch/status`，可以暂不填 `data_ramdisk`/`unique_chip_id`；但执行 `build payload` 前必须补齐。

---

## 3. 顺序命令清单

以下命令默认在 **UniXNU 主仓** `~/unixnu/UniXNU` 下执行（除特别标注“在设备仓执行”外）。先定义变量，避免路径写错：

```sh
cd ~/unixnu/UniXNU
export DEVICE=../UniXNU-instantnoodlep
export SOC=../UniXNU-sm8250-common
export UEFI=../uefi-instantnoodlep
export OS=ios-16.5-20F66
export WORK="$PWD/out/instantnoodlep/$OS/instantnoodlep"
export IPSW=/home/<user>/unixnu/external/iPhone10,3,iPhone10,6_16.5_20F66_Restore.ipsw
export SEED=/home/<user>/unixnu/external/data.dbr
export TRUST=/home/<user>/unixnu/external/trustcache.img
export DTB="$WORK/device-tree/hardware.dtb"
```

> `WORK` 的目录名由格式 2 规则决定：`out/<board.name>/<os_profile>/<config.name 去掉 _defconfig>`，即 `out/instantnoodlep/ios-16.5-20F66/instantnoodlep/`。

### 3.0 环境自检

```sh
python3 --version
git --version
make --version | head -1
cmake --version | head -1
ninja --version
unifdef -V 2>&1 | head -1
clang --version
ld.lld --version
dtc --version
mformat --version
qemu-system-aarch64 --version || true
command -v fastboot adb || true

# Linux 工具链检查（首次安装：sudo scripts/linux/setup-toolchain.py）
scripts/linux/setup-toolchain.py --check

# 路径与输入存在性
test -f "$DEVICE/board.toml"
test -f "$SOC/soc.toml"
test -f "$UEFI/Resources/Scripts/mkbootimg.py"
test -f "$UEFI/BootShim/BootShim.S"
test -f "$UEFI/Platforms/OnePlus/instantnoodlepPkg/instantnoodlep.dsc"
ls -l /usr/share/AAVMF/AAVMF_CODE.fd /usr/share/AAVMF/AAVMF_VARS.fd 2>/dev/null || true
```

**预期结果**

- Python ≥ 3.11（主仓 `unixnu` 入口硬性检查：低于 3.11 直接退出 `unixnu needs Python 3.11 or newer`）。
- `scripts/linux/setup-toolchain.py --check` 报告主机工具、头文件和库链接满足；首次使用前执行 `sudo scripts/linux/setup-toolchain.py`（或 `--package-manager none --llvm-config <path>`）。
- `mformat`、`dtc`、`clang`、`ld.lld`、`llvm-objcopy`、`llvm-nm` 可用；若准备跑 `smoke.sh`，`qemu-system-aarch64` 与 AAVMF 可用。
- 三个兄弟目录和 Mu-Silicium 必需文件存在；AAVMF 存在或知道 `--firmware` 路径。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `unixnu needs Python 3.11 or newer` | WSL Python 太旧；安装 3.11+ 或使用主仓 CI 的 3.12/3.13 |
| `mformat not found on PATH (brew install mtools)` / `dtc` / `clang` 缺失 | 安装 `mtools`、`device-tree-compiler`、`clang`/`lld`/`llvm`；提示里的 `brew install` 是 macOS 文案 |
| `... missing; run "sudo scripts/linux/setup-toolchain.py ..."` | Linux 工具链未装或前缀不对；执行安装并重开 shell |
| `../UniXNU` 不存在（`scripts/package.sh`） | 目录名不符合 `board.toml [package] unixnu = "../UniXNU"`；改名或建符号链接 |
| `feeds.toml needs a source with kind = "soc" and name = "sm8250"` / `... is not a directory` | `../UniXNU-sm8250-common` 缺失或目录名不符 |
| `the firmware needs a Mu-Silicium checkout: --uefi DIR` / `... is not a Mu-Silicium checkout` | 未传 `--uefi` 或该目录缺 `Resources/Scripts/mkbootimg.py` |
| `error: no AAVMF firmware found; pass --firmware`（QEMU） | 安装 `qemu-efi-aarch64` 或用 `qemu-run.py --firmware` 指定 |

### 3.1 `fetch`：拉取源码与 IPSW 成员

```sh
./unixnu fetch -D "$DEVICE" --os "$OS"
# 可选：查看/提取 IPSW 成员（package.sh --check 的 deps 步骤会自动执行 ipsw fetch）
./unixnu ipsw info -D "$DEVICE" --os "$OS"
./unixnu ipsw fetch -D "$DEVICE" --os "$OS"
# 或者直接使用 packaging 脚本的 deps 路径（见 4.1）：
# (cd "$DEVICE" && scripts/package.sh --check --os "$OS")
```

**预期结果**

- 更新主仓/设备仓/SoC 仓子模块；按 `feeds.toml` 与 OS profile 拉取 `xnu`（iOS 16.5 使用 `xnu-8796.121.2` / commit `c54f35ca...`，不是主仓 `feeds.toml` 默认的 10063 版本）、`libplatform`、`libdispatch`、`AvailabilityVersions`、`edk2`（Mu_Basecore，含子模块）、`libpthread`、`corecrypto-2023`、`IOStorageFamily` 等；写入/更新设备仓 `unixnu.lock`。
- 生成 `out/state.json`、`out/feeds/*`。
- 不执行 `ipsw fetch` 时，IPSW 成员在后续 `build kernel`/`payload` 需要时按 `--ipsw` 读取；`scripts/package.sh` 的 `deps` 会额外执行 `unixnu ipsw fetch`（按 profile 的 `fetch` 列表提取 `KernelCache`、`DeviceTree`、`StaticTrustCache`、`Cryptex1,SystemTrustCache`）。
- 若 SoC 源为 `feeds.toml` 的 `local` 条目，`status` 会显示本地源未由 `unixnu.lock` 固定（预期现象）。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| 网络失败 / git 认证失败 | 检查代理、GitHub 访问；`fetch` 需要网络 |
| `source sm8250: ... is not a directory` | SoC 兄弟目录路径错误或为空 |
| `unixnu: ...` 解析错误、TOML 语法错误 | 检查 `board.toml`、`feeds.toml`、`profiles/os/.../profile.toml` |
| `unixnu.lock` 出现意外改动 | 说明解析到的 commit 与锁定不同；先 `git diff -- unixnu.lock` 审阅，不要盲目提交 |
| 子模块目录为空 | 执行 `git submodule update --init --recursive`；`fetch` 会尝试更新非脏子模块，脏子模块会被跳过并打印提示 |

### 3.2 `defconfig`：合并配置片段

```sh
./unixnu defconfig instantnoodlep_defconfig -D "$DEVICE" --os "$OS"
```

**预期结果**

- 打印类似 `configuration instantnoodlep_defconfig -> out/instantnoodlep/ios-16.5-20F66/instantnoodlep/.config`。
- `.config` 由 `arch:configs/common.config`、`soc:configs/sm8250.config`、`os:configs/ios.config`、`configs/instantnoodlep_defconfig` 依次合并；最后设备 defconfig 覆盖前面片段。
- 关键检查点：`CONFIG_XNU_SOURCE_CORECRYPTO14=y`、`CONFIG_XNU_SOURCE_PTHREAD=y`、`CONFIG_XNU_ARM_DT_PLATFORM=y`、`CONFIG_XNU_ARMCPU=y`、`CONFIG_XNU_NATIVE_UFS=y`、`CONFIG_XNU_NATIVE_ADRENO` 未启用（设备 defconfig 覆盖 common 的 `=y`）、`CONFIG_XNU_QCOM_USB_DEBUG=y`、`CONFIG_XNU_DT_PANIC_REGION=y`、`CONFIG_XNU_CRYPTO_BOOTSTRAP="prelinked"`、`CONFIG_XNU_OWNER_DATA_VOLUME_UUID="00000000-0000-0000-0000-000000000000"`（占位符，内核构建/绑定 seed 时会被替换）。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `... not found; available: instantnoodlep_defconfig` | defconfig 名称或路径错误 |
| `configuration fragment missing: ...` | SoC/arch/OS 片段缺失；检查 `../UniXNU-sm8250-common/configs/sm8250.config`、`profiles/arch/arm64/configs/common.config`、`profiles/os/ios-16.5-20F66/configs/ios.config` |
| `defconfig line N is not CONFIG_NAME=value` | defconfig 行格式错误（只接受 `=y`、`=n`、数字、带引号字符串或 `# CONFIG_X is not set`） |

### 3.3 `status` 校验点

```sh
./unixnu status -D "$DEVICE" --os "$OS"
./unixnu status --json -D "$DEVICE" --os "$OS" > "$WORK/status.json"
```

**预期结果与校验点**

1. 第一行 `device ... (instantnoodlep)`，**不能出现 `[EXAMPLE]`**；出现则说明 `example = true`，但本仓库当前未设置。
2. `output` 等于 `$WORK`。
3. `config` 指向 `$WORK/.config`；若显示 `none (run defconfig)`，说明尚未执行 3.2。
4. `profile` 四层：`arch`（`profiles/arch/arm64`）、`soc`（`../UniXNU-sm8250-common`）、`os`（`profiles/os/ios-16.5-20F66`）、`device`（`../UniXNU-instantnoodlep`）。
5. 组件覆盖：`[components] include` 的 9 个组件（`ArmDTPlatform`、`ArmCpu`、`SoftwareAES`、`XnuPrelink`、`DarwinBoot`、`QcomXnuUsbDebug`、`KonaUfs`、`VerifiedRoot`、`VirtioMmioBlock`）均能解析，不能报 `unknown component`。
6. 补丁顺序：`patch` 行按 `arch:patches/xnu-8796/series` → `soc:patches/xnu/series` → `os:patches/xnu/series` → `device:patches/xnu/series` 展开；当前静态计数为 **56 + 0 + 0 + 2 = 58** 条（以实际输出为准）。设备补丁最后两条是 `component:QcomXnuUsbDebug/patches/darwin22/0001-...` 和 `0002-...`。
7. 本地源：`soc` 显示 `local (feeds)`（未固定，末尾有 `not reproducible: 1 local source(s) are not pinned by unixnu.lock` 属预期）；`QcomXnuUsbDebug`/`KonaUfs` 等来源应与组件目录一致。
8. `status --json` 可检查 `schema_version == 2`、`configuration == "instantnoodlep_defconfig"`、`configured == true`、`profiles` 四层、`components`、`patch_order` 长度、`board.os_profile == "ios-16.5-20F66"`。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `unknown component: KonaUfs` / `unknown component: QcomXnuUsbDebug` | 使用了上游 `UniXNU/UniXNU` catalog 而非带这两个条目的 fork；改用 `zhangp996/UniXNU` 或对应 fork |
| `patch series missing: ...` / `patch missing: ...` | 补丁文件缺失或 series 路径错误；检查 4 个 series 和 `components.toml` 的组件路径 |
| `component source unavailable: QcomXnuUsbDebug; run unixnu fetch` | 尚未 `fetch` 或主仓 `drivers/QcomXnuUsbDebug` 为空 |
| 出现 `[EXAMPLE]` | `board.toml` 被改回 `example = true`；构建和 bootimg 会拒绝 |
| `configured: false` | 先执行 3.2 的 `defconfig` |

### 3.4 `build kernel`：内核与预链接

```sh
# 正式构建：不要带 --config configs/diagnostic.toml，也不要设置 UNIXNU_DIAGNOSTIC_AMFI=1
JOBS=$(nproc) UNIXNU_UNIQUE_CHIP_ID="$UNIXNU_UNIQUE_CHIP_ID" \
  ./unixnu build kernel -D "$DEVICE" --os "$OS" \
  --uefi "$UEFI" \
  --ipsw "$IPSW" \
  --data-ramdisk "$SEED"
```

> 说明：
> - `--data-ramdisk "$SEED"` 让内核步骤调用 `runtime.bind_seed()`，把 seed 的 APFS 卷 UUID 写入 `.config` 的 `CONFIG_XNU_OWNER_DATA_VOLUME_UUID`；若省略，后续单独 `build payload` 会因 UUID 不匹配而拒绝，需重建内核。
> - `--ipsw` 可传本地 IPSW 路径或 HTTPS URL；省略时使用 profile 的默认 URL。使用本地路径可避免重复下载。
> - 不要把 `UNIXNU_DIAGNOSTIC_AMFI=1` 或 `--config configs/diagnostic.toml` 用于正式冒烟；诊断模式会改变预链接并触发 `diagnostic_amfi=true`，不能作为正式镜像结论。

**预期产物**

- `$WORK/kernel/kernel.macho`：预链接后的 arm64 `MH_EXECUTE` 内核；`PRELINK-RECORD.md` 记录过 55,611,392 B / 55,877,632 B 等不同构建结果，**内核/预链接不是位复现的**，不要以固定 sha256 作为门禁，应以 `kernel.json` 的组件数、slide、预链接输入和日志为准。
- `$WORK/kernel.json`（或 `kernel/kernel.json`，以实际输出为准）：应记录预链接组件（`PRELINK-RECORD.md` 记录 30 个可执行组件、7 个 kernel interfaces、`slide = -0xdcc000`）、`prelink_inputs`（补丁列表、`diagnostic_amfi=false`）、`prelink_skipped` 不存在（确实执行了预链接）。
- `$WORK/.config`：若传了 `--data-ramdisk`，其中 `CONFIG_XNU_OWNER_DATA_VOLUME_UUID` 应从占位符变为 seed 的 UUID（可用 `grep` 核对，但不要把 UUID/seed 写进公开日志以外的敏感记录）。
- 日志：`$WORK/logs/kernel.log`、`prelink.log`、`component-KonaUfs.log`、`component-QcomXnuUsbDebug.log`、`component-ArmDTPlatform.log` 等；失败时日志是首要证据。
- 构建树：`$WORK/tree/`、`$WORK/tree/.cache/xnu-work/`、`$WORK/tree/build/xnu/ios-obj/`、`$WORK/xnu-inputs.json`、`$WORK/xnu-patches.list`。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `no configuration: run "unixnu defconfig NAME" first` | 未执行 3.2 |
| `... missing; run "sudo scripts/linux/setup-toolchain.py ..."` | Linux 工具链未安装/不完整 |
| `Build inputs missing:` | `kernel.preflight()` 检查的归档脚本/源文件缺失；按列表补 `fetch` 或组件源 |
| `component source unavailable: ...` | 组件未拉取；检查 `drivers/` 与子模块 |
| 补丁 `git apply` 失败 / `xnu-inputs.json` 与预期不符 | 检查 4 个 series 是否全部存在、XNU 源版本是否为 `xnu-8796.121.2`（`c54f35ca`）、设备补丁是否引用了不存在的组件路径；查看 `logs/kernel.log` |
| `component-KonaUfs` 失败：`build-virtio-mmio-bindings.py` 不接受 `KonaUfs` / 链接出现 `__ZTV20IOBlockStorageDevice` 未定义 / 缺 `build/storage-abi/interface-audit.json` | 当前主仓快照的已知源码阻断（`docs-audit/remediation.md` §12）；记录为“阻断（源码/输入缺失）”，不要靠改环境参数绕过 |
| `... does not match the kernelcache this board was qualified against (sha256 ...)` | IPSW 不是 iOS 16.5 20F66 或解出的 kernelcache 不匹配 `profiles/os/ios-16.5-20F66/profile.toml` 的 `kernelcache_sha256`；核对 `--ipsw` 与 `[ipsw.sha256]` |
| `the native UFS root kernel lacks the linked sheng PMGR integration`（后续 payload 步骤） | `_sheng_pmgr_run` 未链接/未导出；按 `docs/security-bringup.md` 与 `docs-audit/remediation.md` §12 记录阻断，检查 `llvm-nm --defined-only "$WORK/kernel/kernel.macho" \| grep _sheng_pmgr_run` |
| `clang frontend command failed due to signal` 等瞬时崩溃 | 仓库审计记录过 clang-24 瞬时崩溃、重试通过；先保留日志，再在资源充足（内存/磁盘/`JOBS` 降低）时重试一次，仍失败则记录为构建失败 |
| 预链接报组件/指针/重定位错误 | 查看 `prelink.log` / `kernel.json`；确认未误开 `UNIXNU_DIAGNOSTIC_AMFI=1`、未用错 profile（不要选实验性 `ios-16.5-20F66-8796`） |

### 3.5 `build package`：UniXNU EFI package

```sh
JOBS=$(nproc) ./unixnu build package -D "$DEVICE" --os "$OS" -j "$(nproc)"
```

**前置条件**

- `unixnu fetch` 已拉取 `edk2`（Mu_Basecore）及其子模块，或通过 `--edk2 DIR` / `UNIXNU_EDK2` 提供含 `MdePkg/MdePkg.dec` 的 edk2 树。
- 主机有 `clang`、`lld-link`、`llvm-lib`、`llvm-rc`、`llvm-objcopy`、`llvm-nm`、`make`、`python3`；若 `CLANG_BIN` 未设置，驱动会从主机工具链目录查找（`package.build()` 调用 `util.clang_bin()`）。

**预期产物**

- `$WORK/package/Build/Out/AARCH64-DEBUG/`（`--target RELEASE` 时为 `AARCH64-RELEASE/`）下至少包含：
  - `UniXNU.efi`
  - `UniXNUDxe.efi`
  - `UniXNURamDiskDxe.efi`
  - `HelloPayload.efi`
  - `SampleDriver.efi`
  - `XnuTest.efi`
- 日志：`$WORK/logs/package.log`。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `no edk2 tree: pass --edk2 DIR (a Mu_Basecore checkout) or run "unixnu fetch" for the edk2 source` | 未 `fetch` 或 `--edk2` 未指向含 `MdePkg/MdePkg.dec` 的树 |
| `... is not an edk2 or Mu_Basecore tree` | 路径错误 |
| `error: no edk2 tree at ...` / `MdePkg submodules are missing`（来自 `package/build.sh`） | 初始化 edk2 子模块：`git -C <edk2> submodule update --init --depth 1 MdePkg/Library/BaseFdtLib/libfdt MdePkg/Library/MipiSysTLib/mipisyst BaseTools/Source/C/BrotliCompress/brotli` |
| CLANGPDB 工具缺失 / 版本不一致 | 确认 `clang`、`lld-link`、`llvm-lib`、`llvm-rc` 在同一 LLVM 版本目录；用 `--clang-bin DIR` 或 `CLANG_BIN` 指定 |
| EDK II 编译错误 | 查看 `$WORK/logs/package.log`；不要修改 `scripts/package.sh`（设备仓脚本是固定模板） |

### 3.6 `build firmware`：Mu-Silicium 固件卷

```sh
JOBS=$(nproc) ./unixnu build firmware -D "$DEVICE" --os "$OS" \
  --uefi "$UEFI" -j "$(nproc)"
# 如需 RELEASE：追加 --target RELEASE
```

**前置条件与集成核对**

- Mu-Silicium checkout 必须是本板固件仓库，且存在：
  - `Resources/Configs/instantnoodlep.toml`（`[uefi_fd] base = 0x9E400000, size = 0x400000`）
  - `Platforms/OnePlus/instantnoodlepPkg/instantnoodlep.dsc`
  - `Platforms/OnePlus/instantnoodlepPkg/instantnoodlep.fdf`
  - `BootShim/BootShim.S`
  - `Resources/Scripts/mkbootimg.py`
- `[firmware] submodules = ["Binaries", "Common/Mu", "Common/Mu_OEM_Sample", "Silicium-ACPI"]` 必须能初始化；`edk2` 来自主仓 `feeds.toml` 的 `edk2`（Mu_Basecore），`board.toml` 的 `{edk2}` package 路径指向它。
- 必需集成静态核对（当前 Mu-Silicium 快照）：
  - `instantnoodlep.dsc` 的 `[Components]` 含 `UniXNUPkg/Application/UniXNU/UniXNU.inf`、`UniXNUPkg/Driver/UniXNUDxe/UniXNUDxe.inf`、`UniXNUPkg/Driver/UniXNURamDiskDxe/UniXNURamDiskDxe.inf`、`DarwinBootPkg/Driver/DarwinBoot.inf`、`MdeModulePkg/Universal/Disk/DiskIoDxe/DiskIoDxe.inf`、`FatPkg/EnhancedFatDxe/Fat.inf`。
  - `instantnoodlep.fdf` 通过 `!include Include/DXE.inc` 引入上述 UniXNU/DarwinBoot/RamDisk/DiskIo/Fat 条目（`Include/DXE.inc:110-115`），`APRIORI.inc` 也包含 `DiskIoDxe`/`Fat`。若换用其他固件 checkout，先核对这些条目，否则会出现“菜单无负载项”或 `UniXNURamDiskDxe` 缺失。

**预期产物**

- `$UEFI/Build/instantnoodlepPkg/DEBUG_CLANGPDB/FV/SILICIUM_UEFI.fd`（`--target RELEASE` 时为 `RELEASE_CLANGPDB`）。
- 文件大小必须精确等于 `0x400000` = **4,194,304 字节**（`board.toml [firmware.fd]` 与 `Resources/Configs/instantnoodlep.toml [uefi_fd] size` 一致）；`stat -c '%s'` 核对。
- 日志：`$WORK/logs/firmware.log`、`basetools.log`（若构建 BaseTools）、`firmware-preflight.log`（本板 `[firmware]` 未列 `preflight`，通常不生成）。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `the firmware needs a Mu-Silicium checkout: --uefi DIR` | 未传 `--uefi` 或未设 `UNIXNU_UEFI` |
| `... is not a Mu-Silicium checkout` | 目录缺 `Resources/Scripts/mkbootimg.py` |
| `git -C ... submodule update` 失败 | 子模块网络/权限问题；在 `$UEFI` 手动 `git submodule update --init --recursive` 后重试 |
| `... missing or not 0x400000 bytes` | FD 路径/大小不符；检查 `[firmware] fd` 模板与 `--target` 是否匹配，或 DSC/FDF 构建未产出 |
| `CLANG_BIN` / `clang`、`lld-link`、`llvm-lib`、`llvm-rc` 缺失或版本不一致 | 安装匹配的 LLVM/LLD，用 `--clang-bin DIR` 或 `CLANG_BIN` 指定 |
| EDK II 编译错误（缺包、缺 INF、子模块空） | 查看 `logs/firmware.log`；核对 `[firmware] packages` 和 Mu-Silicium 子模块 |

### 3.7 `build payload`：FAT 负载卷

**WSL 推荐命令（已有 seed + 单个 trust cache，不触发 macOS 工具）**

```sh
JOBS=$(nproc) ./unixnu build payload -D "$DEVICE" --os "$OS" \
  --uefi "$UEFI" \
  --ipsw "$IPSW" \
  --kernel "$WORK/kernel/kernel.macho" \
  --data-ramdisk "$SEED" \
  --trust-cache "$TRUST" \
  --unique-chip-id "$UNIXNU_UNIQUE_CHIP_ID"
```

> 关键说明：
> - `--data-ramdisk "$SEED"` 必须是已存在的 packed `DBRDISK1` seed（本板 `[payload.adt] packed_data_ramdisk = true`），并且其 APFS UUID 与内核 `.config` 中绑定的 UUID 一致。
> - `--trust-cache "$TRUST"` 必须是**单个** IMG4 包装或原始 Apple v2 trust cache，且 sha256 命中 `board.toml [payload] trust_cache_sha256` 的三个哈希之一（例如 `ipsw fetch` 解出的 `StaticTrustCache` 或原始 `trst`）。当前 `payload.py` 的 `fileset_trustcache()` 不接受 `bundle-ipsw-trust.py` 生成的多个模块的 `owner-trust.bundle`；省略 `--trust-cache` 会触发 runtime builder 生成多模块 bundle，可能导致 `trust cache v2 entry count ... does not match ... bytes`。
> - `--unique-chip-id` 也可通过环境变量 `UNIXNU_UNIQUE_CHIP_ID` 提供；本板 `board.toml [payload.adt] unique_chip_id = "required"`，缺少会直接拒绝。
> - 正式构建**不要**加 `--config configs/diagnostic.toml`；该 overlay 只用于诊断镜像，会加入 `boot-progress=2`、`build-tag=diag`、`amfi_get_out_of_my_way=1`、`kona-allow-unverified=1`、`kona-cs-attach-nocheck=1`、`cs_debug=1`。
> - 若在 macOS 上首次生成 seed：使用 `.github/workflows/data-seed.yml`（`gib=8`）或 `sudo python3 scripts/prepare-data-seed-ci.py --unixnu ../UniXNU --gib 8 --output <data.dbr>`；这些命令在 WSL 上不可用（缺 `hdiutil`）。`--init-data` 在 WSL 上会在 `build-boot-runtime.py` 的 `os_mount()` 处失败。
> - `--skip-setup` 当前不可用（`board.toml [payload]` 无 `skip_setup_tool`）；如需跳过 Setup，在 macOS 生成 seed 时用 `scripts/make-data-seed.py ... --skip-setup`，不要把它传给当前 `unixnu build payload`。

**预期产物**

- `$WORK/payload/payload.img`：FAT 卷，大小由 `[payload] size_mib = 128` 决定，预期 **134,217,728 字节**（`ls -l` 核对）；卷标 `IN2020`；包含 `EFI/UniXNU/unixnu.toml`、`EFI/UniXNU/Payloads/kernel.macho`、`kernel.macho.adt`、`kernel.macho.trustcache`、`scratch-data.img` 等。
- `$WORK/payload/payload.json`：至少核对
  - `size_mib` 为 `128`
  - `unique_chip_id` 与输入 `<seed>` 对应（记录中不要写明文 seed；可写来源和指纹）
  - `kernel_args` 是正式 10 项：`-v debug=0x14e boot-progress=1 -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 build-tag=in2020`（不含诊断开关）
  - `kernel_sha256`、`adt_sha256`、`payload_sha256`、`payload_bytes`、`trust_cache_sha256`、`trust_cache_fileset_sha256`、`data_ramdisk_sha256` 均存在且非空
  - `skip_setup` 为 `false`（正式路径）
  - `hardware_tested` 为 `false`（构建产物默认字段，不代表真机结果）
- `$WORK/runtime/inputs.json`（若 runtime 阶段执行）：记录 `data_volume_uuid`、`inputs` 各文件 sha256；`data_volume_uuid` 应与 `.config` 和 seed 一致。
- `$WORK/device-tree/hardware.dtb`：由 `payload` 步骤调用 `dtc` 从 `device:dts/instantnoodlep.dts` + `soc:dts` 编译生成（也是 3.8 `bootimg` 所需的 DTB 来源）。
- 日志：`$WORK/logs/payload.log`、`payload-patch.log`、`payload-seal.log`（若适用）、`payload-adt.log`、`payload-skip-setup.log`（仅 `--skip-setup`）。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `kernel not found: ...; run "unixnu build kernel" or pass --kernel FILE` | 未构建内核或路径错误 |
| `the platform seed is not stored in any repository: pass --unique-chip-id HEX (or UNIXNU_UNIQUE_CHIP_ID)` | 未提供 `<seed>` |
| `No preserved Data seed. Pass --data-ramdisk FILE ... or --init-data ...` | WSL 未提供已有 seed；从 macOS/CI 产物获取 `data.dbr`，不要在 WSL 用 `--init-data` |
| `Data seed UUID differs from the compiled configuration; rebuild the kernel with this seed` | 内核构建时未用同一 seed 绑定 UUID；用 3.4 的 `--data-ramdisk "$SEED"` 重建内核 |
| `--data-ramdisk is a DBRDISK1 packed seed but [payload.adt] packed_data_ramdisk is false` / 反向错误 | seed 格式与 `board.toml [payload.adt] packed_data_ramdisk = true` 不匹配；使用 packed `DBRDISK1` 8 GiB seed |
| `packed Data seed ... B does not fit the 128 MiB payload` / `the payload files take ... MiB; raise size_mib` | seed 或文件过大；核对交付 seed 是 8 GiB 逻辑、约 1,032,320 B 的 packed 文件，而不是未 packed 的 8 GiB 镜像 |
| `... is not one of the trust caches this board accepts` | `--trust-cache` 文件 sha256 不在 `board.toml [payload] trust_cache_sha256`；改用 `ipsw fetch` 得到的原始/IMG4 单缓存并核对哈希 |
| `trust cache v2 entry count ... does not match ... bytes` / `trust cache is neither an IMG4-wrapped nor a raw Apple v2 cache` | 传入了多模块 bundle 或非 v2 缓存；改用单个 IMG4/raw v2 trust cache（见 0.3） |
| `board.toml [payload] has no skip_setup_tool` | 移除了 `--skip-setup`；该选项本板当前不可用 |
| `native UFS root boot needs exactly one pmgr=2` | 启动参数缺少/重复 `pmgr=2`；检查 `board.toml [payload] kernel_args` 与 `--config` 是否覆盖 |
| `the native UFS root kernel lacks the linked sheng PMGR integration` | 内核缺少 `_sheng_pmgr_run`；属于源码/链接阻断，按 0.3 记录 |
| `unsupported kernel argument: ...` / `the kernel command line is ... bytes; the limit is 1000` | 参数格式或长度超限；检查 `[payload] kernel_args` 与 `--kernel-arg` |
| `the latest payload build did not complete; rerun unixnu build payload successfully before bootimg` | 上次 payload 失败留下 `.build-pending`；修复后重跑 payload 成功再 bootimg |
| `mformat not found on PATH (brew install mtools)` | 安装 `mtools` |
| `hdiutil` / `No Data seed`（使用 `--init-data` 或 runtime 生成 seed） | WSL 不具备 macOS 镜像工具；改用已有 seed + trust cache，或转 macOS/GitHub runner |
| 诊断开关意外出现在 `payload.json.kernel_args` | 检查是否传了 `--config configs/diagnostic.toml`、`unixnu.local.toml [build] kernel_args` 或 `--kernel-arg`；正式镜像必须只有 10 项正式参数 |

### 3.8 `bootimg`：Android 启动镜像

先确认 DTB 存在；若 3.7 的 `payload` 已生成 `$WORK/device-tree/hardware.dtb`，可直接使用。也可以单独编译（用于 `package.sh` 单命令路径或 payload 未跑时）：

```sh
mkdir -p "$WORK/device-tree"
dtc -I dts -O dtb -i "$SOC/dts" \
  -o "$DTB" "$DEVICE/dts/instantnoodlep.dts"
```

打包：

```sh
UNIXNU_DTB="$DTB" ./unixnu bootimg -D "$DEVICE" --os "$OS" \
  --uefi "$UEFI" \
  --fd "$UEFI/Build/instantnoodlepPkg/DEBUG_CLANGPDB/FV/SILICIUM_UEFI.fd" \
  --dtb "$DTB" \
  --ramdisk "$WORK/payload/payload.img" \
  -o "$WORK/boot/boot.img"
```

> 若固件用 `--target RELEASE` 构建，把 `--fd` 改为 `.../RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd`。
> `--ramdisk` 可省略：若 `$WORK/payload/payload.img` 存在，`cmd_bootimg` 会自动使用它；但显式传入更利于测试记录可复现。只验证固件/菜单时可用 `--ramdisk none`（此时不要求 payload 完整）。

**预期产物**

- `$WORK/boot/boot.img`：Android boot image，header v2，`base = 0`、`kernel_offset = 0x8000`、`tags_offset = 0x100`、`pagesize = 4096`、`kernel_compression = none`、`dtb_in_header = true`、`ramdisk_offset = 0x2400000`、`dtb_offset = 0x1f00000`。
- `$WORK/boot/boot.json`：至少核对
  - `header_version: 2`
  - `kernel_compression: "none"`（与 `board.toml [bootimg.image]` 一致）
  - `ramdisk_address: "0x2400000"`（`base 0 + ramdisk_offset 0x2400000`）
  - `dtb_address: "0x1f00000"`（`base 0 + dtb_offset 0x1f00000`）
  - `dtb_bytes > 0`、`ramdisk_bytes = payload.img` 大小（134,217,728，若 payload 已打包）
  - `fd_sha256`、`dtb_sha256`、`image_sha256`、`image_bytes`
  - `size_mib: 128`
  - `hardware_tested: false`
  - `reproducible` / `reproducible_reason`：`bootimg.source_state()` 只检查 UniXNU 主仓 checkout 是否干净；不能据此宣称设备仓/固件 checkout 可复现，记录时需单独记录设备仓和 Mu-Silicium 状态。
- `bootimg` 内部会解包并逐部分校验：magic、header 版本/加载地址、gzip/firmware 或 raw 数据、DTB 字段、ramdisk 字节、ramdisk 与 DTB 加载区间是否重叠。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `device tree (--dtb) not found: None` | 未传 `--dtb`/`UNIXNU_DTB` 且 `board.toml` 无 `[bootimg] dtb`；用 3.8 的命令传 `--dtb` 或导出 `UNIXNU_DTB` |
| `firmware volume not found: ...; run ./unixnu build firmware --uefi ...` | `--fd` 路径错误或固件未构建；核对 `--target` 对应的 `DEBUG_CLANGPDB`/`RELEASE_CLANGPDB` |
| `firmware volume is 0x... bytes, the device config says 0x400000` | FD 大小不匹配；重新构建固件并检查 `[uefi_fd] size` |
| `invalid compiled device tree` / `dtb field is not a valid FDT` | DTB 编译错误或传了错误文件；用 `dtc -I dtb -O dts "$DTB" >/dev/null` 自检 |
| `ramdisk load range ... overlaps the device tree ...; relocate the ramdisk` | payload 变大或 `[bootimg.image] ramdisk_offset/dtb_offset` 被改动；当前 128 MiB @ `0x02400000` 应不与 `0x01f00000` 的 4 MiB DTB 区间重叠，检查实际 payload 大小与 board.toml |
| `the latest payload build did not complete; rerun unixnu build payload successfully before bootimg` | 先成功重跑 payload |
| `ramdisk bytes differ` / `gzip and firmware do not round-trip` / `dtb field does not match` | 打包校验失败，保留 `boot.json`/日志，检查输入文件是否在构建期间被替换 |
| 缺 `clang` / `llvm-objcopy` / `llvm-nm` / `dtc` | 安装对应工具；`BootShim` 编译与 bootimg 校验需要它们 |

### 3.9 `smoke.sh`：QEMU 通用 UEFI 冒烟

设备仓库没有 `smoke.sh`；从 UniXNU 主仓运行：

```sh
cd ~/unixnu/UniXNU
JOBS=$(nproc) bash package/Scripts/smoke.sh
```

**前置条件**

- `qemu-system-aarch64` 可用；AAVMF/EDK2 AArch64 固件在常见路径（`/usr/share/AAVMF/AAVMF_CODE.fd`、`/usr/share/AAVMF/AAVMF_VARS.fd` 或发行版 `edk2-aarch64-code.fd`），或通过 `qemu-run.py --firmware` 指定。
- `dtc`、`mtools`（或 `FAT_PYTHON` 指向带 `pyfatfs` 的 Python，用于场景 4）。
- `package/Mu_Basecore` 已初始化，或设置 `UNIXNU_EDK2` 指向含 MdePkg 子模块的 edk2 树；`smoke.sh` 会先执行 `package/build.sh -b DEBUG`。
- 该脚本只验证主仓 `package/` 的通用 UEFI 场景（默认项、键盘、降级、块切片、kext 暂存、布局），**不加载板级 `boot.img`、不验证 `instantnoodlep` 的固件/内核/payload**。不要把它记为板级启动通过。

**预期产物**

- 脚本成功结束时最后一行：`== smoke test passed; logs and menu.png in .../package/Build/Smoke`。
- 产物在 `package/Build/Smoke/`：`default.log`、`keys.log`、`degraded.log`、`slice.log`、`kext-*.log`、`portrait.log`、`threshold.log`、`menu.png`、`portrait.png`。
- 日志中应出现脚本 `--expect` 的关键标记（如 `UNIXNU: UniXNU ... starting as application`、`UNIXNU-HELLO: RESULT PASS ...`、`UNIXNU: menu: shown 4 entries` 等）；场景 4 若缺少 mtools/pyfatfs 会打印 `skipped`，需在记录中注明未覆盖。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `error: no edk2 tree at ...` / `MdePkg submodules are missing` | 初始化 `package/Mu_Basecore` 子模块或设置 `UNIXNU_EDK2` |
| `qemu-system-aarch64 not found` | 安装 QEMU（WSL：`sudo apt install qemu-system-arm qemu-efi-aarch64`；macOS：`brew install qemu`） |
| `error: no AAVMF firmware found; pass --firmware` | 安装 `qemu-efi-aarch64` 或手动指定固件 |
| 场景超时 / `expect` 未匹配 / `reject` 命中 | 查看对应 `package/Build/Smoke/*.log` 与截图；这是主仓 package 场景失败，不等于板级固件问题，但应记录失败日志和镜像/commit |
| 场景 4 被跳过 | 安装 mtools 或准备带 `pyfatfs` 的 `FAT_PYTHON` 后重跑，记录覆盖状态 |

> 可选：主仓还有 XNU 入口 fixture（`scripts/qemu-entry/make-dt.py`、`package/Scripts/qemu-run.py`），可配合板级 `kernel.macho`/ADT/DarwinBoot 做 QEMU 入口实验；它仍不是真机结果，且需要额外准备 ESP/输入。若执行，请在记录中写明所用 fixture、内核和 ADT 哈希，并标注“QEMU 运行（XNU 入口 fixture）”。

### 3.10 单命令路径 `scripts/package.sh`（等价于完整 release）

`scripts/package.sh` 存在，不是缺失项。它在设备仓执行，内部调用 `../UniXNU/unixnu release -D <device> ...`，固定步骤：`deps` → `preflight` → `patches` → `build`（kernel/package/firmware/payload）→ `pack` → `verify`。

```sh
cd ~/unixnu/UniXNU-instantnoodlep

# 先确保 DTB 存在（或让 payload 步骤生成后仍可通过 UNIXNU_DTB 指向同一路径）
mkdir -p ../UniXNU/out/instantnoodlep/ios-16.5-20F66/instantnoodlep/device-tree
dtc -I dts -O dtb -i ../UniXNU-sm8250-common/dts \
  -o ../UniXNU/out/instantnoodlep/ios-16.5-20F66/instantnoodlep/device-tree/hardware.dtb \
  dts/instantnoodlep.dts

UNIXNU_UNIQUE_CHIP_ID="$UNIXNU_UNIQUE_CHIP_ID" \
UNIXNU_DTB="$PWD/../UniXNU/out/instantnoodlep/ios-16.5-20F66/instantnoodlep/device-tree/hardware.dtb" \
scripts/package.sh --os ios-16.5-20F66 \
  --uefi ../uefi-instantnoodlep \
  --data-ramdisk "$SEED" \
  --trust-cache "$TRUST" \
  --unique-chip-id "$UNIXNU_UNIQUE_CHIP_ID"
```

**预期产物**

- `out/instantnoodlep/ios-16.5-20F66/instantnoodlep/kernel/kernel.macho`
- `out/.../payload/payload.img`
- `out/.../boot/boot.img`
- `out/.../package.manifest.json`（含 `revisions`、`patches`、`kernel_command_line`、`kernel_command_line_bytes`、`outputs` 尺寸/sha256，以及 runtime 存在时的 `runtime` 字段）
- `verify` 会检查产物存在、sha256 与 manifest 一致、kernel command line < 1000 字节、若配置 `[package] boot_partition_bytes` 则检查 boot.img 大小。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `No such file or directory` 指向 `../UniXNU` | 主仓目录名不是 `../UniXNU`；改名/建符号链接 |
| `device tree (--dtb) not found: None`（pack 步骤） | 未导出 `UNIXNU_DTB`；`release` 的 `cmd_release` 会清空 `args.dtb` 且公共参数没有 `--dtb`，只能用 `UNIXNU_DTB` 或补 `board.toml [bootimg] dtb`（本次不改） |
| `payload` 失败（seed/trust/UUID/PMGR） | 见 3.7；修正输入后重跑，不要带诊断 overlay |
| `kernel` 失败（KonaUfs bindings/链接） | 见 3.4 的已知阻断；记录为源码阻断 |
| `verify` 报 `... differs from the manifest` / `output missing` | 构建期间产物被改动或步骤未产出；查看 `package.manifest.json` 与各步骤日志 |
| `boot.img is ... bytes; the boot partition holds ...` | 若未来设置了 `[package] boot_partition_bytes`；当前 board.toml 未设置 |

---

## 4. 门禁检查与产物核对

### 4.1 `package.sh --check`（配置/依赖/补丁门禁）

在设备仓执行（WSL 可做）：

```sh
cd ~/unixnu/UniXNU-instantnoodlep
scripts/package.sh --check --os ios-16.5-20F66
```

**预期输出**

- 依次打印 `step deps`、`step preflight`、`step patches`，以及 `patch 01 ...` 到最后一个补丁；
- 最后一行类似：`check done: 58 patches, configuration instantnoodlep_defconfig, OS ios-16.5-20F66`（当前静态计数为 58；若补丁 series 更新，以实际输出和 `status` 为准）；
- 不执行 `build`、`pack`、`verify`，不要求 `--uefi`、seed、Data seed、`mtools` 或固件工具链；但需要网络/git 和 `../UniXNU`、`../UniXNU-sm8250-common`。
- 如果已有依赖缓存，可追加 `--no-deps`（跳过 fetch/ipsw fetch）做快速静态回归；首次或锁文件变更后不要加。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `python3: can't open file .../../UniXNU/unixnu` / `No such file` | `../UniXNU` 路径不对 |
| `source sm8250: ... is not a directory` | `../UniXNU-sm8250-common` 缺失或为空 |
| `unknown component: KonaUfs` / `QcomXnuUsbDebug` | 主仓 catalog 不是本板 fork（缺条目）；换用 `zhangp996/UniXNU` |
| `patch series missing` / `patch missing` | 4 个 series 或组件补丁缺失 |
| `deps` 阶段网络/IPSW 错误 | 修复网络/本地 IPSW（`--ipsw` 传给 `package.sh`）或使用 `--no-deps` 但需已有缓存 |

### 4.2 `porting-record.py check`（记录门禁）

在 UniXNU 主仓执行（WSL 可做）：

```sh
cd ~/unixnu/UniXNU
python3 scripts/porting-record.py check --device ../UniXNU-instantnoodlep
# 分支改动门禁（CI 使用）：
python3 scripts/porting-record.py check --device ../UniXNU-instantnoodlep --base origin/main
# 组件 revision 存在性校验（需网络；CI 另有独立步骤）：
python3 scripts/porting-record.py check --device ../UniXNU-instantnoodlep --verify-components
```

**预期输出**

- `instantnoodlep: 14 structured areas checked`（若加 `--verify-components` 则末尾带 `, component revisions verified`）。
- 校验内容：`porting.toml` 的 `device.name/soc/os_profile` 与 `board.toml` 一致；13 个必需区域齐全（本记录另有额外 `usb-debug` 区域，共 14）；每个所选组件及依赖有区域覆盖；证据引用文件存在；`host`/`device` 证据带 `command` 和 40 位 `revision`；`--base` 时每个改动的代码路径有 owner 区域且更新了 `findings`/`evidence`。
- 设备仓 `.github/workflows/porting-record.yml` 在 `ubuntu-latest` 上运行同一 checker，并额外校验组件 revision 在 GitHub 存在。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `device.name must match board.toml` 等身份错误 | `porting.toml` 与 `board.toml` 身份不一致（注意当前是 `SM8250` / `ios-16.5-20F66`，不是旧模板 `SM8550` / `ipados-17.7.11`） |
| `unknown component: ...` | checker 的 `components.toml` 缺条目；使用 fork catalog |
| `missing areas` / `... requires concrete entries` | 补齐区域/字段 |
| `evidence file missing` | 证据引用的仓库内文件不存在 |
| `...: add its owner area and paths to porting.toml` / `update <area> findings or evidence` | 改动路径未归属或对应区域未更新；按 `docs/zh/porting/records.md` 修改记录（本次不改） |
| `component ... does not exist (HTTP ...)` | `--verify-components` 时组件 revision 未发布或网络/GitHub token 问题 |

### 4.3 单元测试（主仓，WSL 可做）

```sh
cd ~/unixnu/UniXNU

# 驱动离线自检（需要 mformat/mcopy，即 mtools）
python3 scripts/check-unixnu.py

# unixnu 驱动测试
python3 scripts/unixnu/test_boot_template.py
python3 scripts/unixnu/test_ipsw.py
python3 scripts/unixnu/test_kernel.py
python3 scripts/unixnu/test_udif.py
python3 scripts/unixnu/test_vendor_boot.py

# tests 目录
python3 -m unittest discover -s tests/build -v
python3 -m unittest discover -s tests/terminal -v
```

**预期结果**

- 各脚本以退出码 0 结束，unittest 输出 `OK`；`scripts/unixnu/test_boot_template.py` 也是 `macos.yml` 的前置自检。
- `scripts/check-unixnu.py` 需要 `mtools`；在缺少 `mformat` 的最小环境中会以 `mformat not found on PATH (brew install mtools)` 失败，这是环境缺依赖，不是代码失败（安装 `mtools` 后重跑）。
- `tests/macos` 依赖 macOS 镜像/账号工具，不在 WSL 门禁内；如需运行放到 macOS/CI。`tests/codesign` 按需运行，若需特定工具请单独记录。

**失败分支**

| 现象 | 原因 / 处理 |
| --- | --- |
| `mformat not found on PATH` | 安装 `mtools` |
| `ModuleNotFoundError` / 路径错误 | 从 UniXNU 主仓根目录运行，且 Python ≥ 3.11 |
| 测试断言失败 | 保留完整输出与主仓 commit；先确认是否由本地未提交改动或子模块未初始化引起 |
| `test_udif.py` 缺 `lzfse` | 安装 `lzfse` 或使用 Linux 工具链脚本提供的 lzfse；记录未覆盖项 |

### 4.4 产物核对清单

以 `$WORK=out/instantnoodlep/ios-16.5-20F66/instantnoodlep` 为基准：

| 产物 | 路径 | 核对项 |
| --- | --- | --- |
| 配置 | `$WORK/.config` | 存在；合并片段顺序正确；`CONFIG_XNU_NATIVE_UFS=y`、`CONFIG_XNU_QCOM_USB_DEBUG=y`、`CONFIG_XNU_NATIVE_AES` 未启用；`CONFIG_XNU_OWNER_DATA_VOLUME_UUID` 已绑定 seed（若使用 seed） |
| 状态 | `$WORK/status.json`（手动保存时） | `schema_version:2`、`configured:true`、四层 profile、9 个组件、58 条补丁顺序 |
| 内核 | `$WORK/kernel/kernel.macho` + `kernel.json` | 非空、Mach-O arm64 `MH_EXECUTE`；`kernel.json` 预链接组件/slide/输入符合 `PRELINK-RECORD.md`；正式构建 `diagnostic_amfi=false` |
| Package | `$WORK/package/Build/Out/AARCH64-DEBUG/*.efi` | `UniXNU.efi`、`UniXNUDxe.efi`、`UniXNURamDiskDxe.efi`、`HelloPayload.efi`、`SampleDriver.efi`、`XnuTest.efi` 存在 |
| 固件 | `$UEFI/Build/instantnoodlepPkg/DEBUG_CLANGPDB/FV/SILICIUM_UEFI.fd` | 存在且大小精确为 `4,194,304` 字节；DSC/FDF 含必需 UniXNU/DarwinBoot/RamDisk/DiskIo/Fat 集成 |
| 负载 | `$WORK/payload/payload.img` + `payload.json` | `payload.img` 为 128 MiB（134,217,728 B）；`payload.json` 的 `size_mib`、`kernel_args`（10 项正式参数）、`unique_chip_id`、`trust_cache_sha256`、`data_ramdisk_sha256`、`payload_sha256`、`hardware_tested=false` |
| 运行时输入 | `$WORK/runtime/inputs.json`（若生成） | `data_volume_uuid` 与 `.config` 和 seed 一致；输入 sha256 记录完整 |
| 设备树 | `$WORK/device-tree/hardware.dtb` | 存在、可被 `dtc` 解析；由 `device:dts/instantnoodlep.dts` + `soc:dts` 生成 |
| 启动镜像 | `$WORK/boot/boot.img` + `boot.json` | `header_version:2`；`ramdisk_address:0x2400000`；`dtb_address:0x1f00000`；`dtb_bytes>0`；`ramdisk_bytes>0`；`fd_sha256`/`dtb_sha256`/`image_sha256` 非空；`size_mib:128`；`hardware_tested:false` |
| 清单（release） | `$WORK/package.manifest.json` | 产物大小/sha256 与文件一致；`revisions` 记录各模块；`kernel_command_line` 与 `payload.json` 一致且 <1000 字节；无 `verify` 错误 |
| 日志 | `$WORK/logs/*.log` | `kernel.log`、`prelink.log`、`package.log`、`firmware.log`、`payload.log`、`bootimg` 相关日志（若产生）可追溯 |
| 源码锁 | `UniXNU-instantnoodlep/unixnu.lock` | 未被意外改动；若改动，审阅后随构建记录说明 |
| 安全状态 | `docs/security-bringup.md` | 当前正式镜像仍有 AMFI/VerifiedRoot/Image4/rootauth 的 `security_bypass`；`boot.json`/`payload.json` 尚无 `security_bypass` 字段，需在测试记录中手工注明，**不得写成“已通过 AMFI/Image4/根卷认证”** |

可选（不属于本次冒烟必跑）：若需要验证根卷/刷写，主仓有 `unixnu build userdata --dry-run` / `build userdata`（Linux 可用 `udif.py` + `lzfse`，输出约 8.3 GB 的 `userdata/userdata-root.img` 和 `userdata-root.json`；需要 IPSW OS/SystemOS 镜像与足够磁盘）；`package.sh` 的 release 流程**不包含** userdata 步骤，需单独记录。

---

## 5. 测试结论记录规范：三状态必须分开

### 5.1 状态定义与证据要求

| 状态 | 含义 | 必备证据 | 不能据此声称 |
| --- | --- | --- | --- |
| **主机测试通过** | 在 WSL/macOS 主机上实际执行了命令并退出码为 0（环境自检、`fetch`/`status`、`package.sh --check`、`porting-record.py check`、单测、`build kernel/package/firmware/payload`、`bootimg` 等） | 完整命令、日期、主机类型（WSL/macOS）、各仓库 40 位 commit 或明确的本地改动、工具链版本、输出路径、产物大小/sha256、日志路径、退出码 | 不能写成“已启动/可启动”“真机通过”；编译通过不等于加载器或内核能运行 |
| **QEMU 运行** | 在 QEMU + AAVMF 中实际运行了某个镜像/场景 | QEMU 与 AAVMF 版本/路径、运行命令、所用 ESP/镜像路径与 sha256、场景、串口日志/截图路径、实际匹配到的 `UNIXNU:`/`UNIXNU-HELLO:` 等标记 | 不能写成“板级启动通过”；`smoke.sh` 只覆盖主仓通用 package 场景，不覆盖 `instantnoodlep` 的固件/内核/payload；若只跑了通用 smoke，应写“QEMU 运行（通用 UEFI package 冒烟）” |
| **真机观察** | 在目标 IN2020 真机上实际 `fastboot boot` / 刷写并观察到结果 | 设备型号/序列、固件版本、镜像 sha256、启动方式、串口/USB 日志来源、实际到达的 bring-up 阶段（1–7）、分项观察 | 不能由主机/QEMU 推断；不能把“跳过 AMFI/Image4/rootauth”写成“验证通过” |

补充规则：

- 三种状态可以同时出现在一份记录里，但**必须逐项标注**；没有执行的项写“未执行/未覆盖”，不要留空或默认通过。
- 未实测的 GPU/显示改动按团队规则保持 Draft，直到真机验证通过；本仓库当前 `[components]` 未选 GPU 驱动，且 `porting.toml` 中 `input`/`gpu`/`network`/`audio`/`power` 为 `planned`，不要写成已实现/已验证。
- 与 `porting.toml` 完成等级对应：`host-verified` 需要 `kind = "host"` 的证据，含 `command` 和 40 位 `revision`；`device-verified` 需要 `kind = "device"` 证据，同样带 `command`/`revision`，并附设备/固件/镜像日志；只有 `implemented` 时不能写 `host-verified`/`device-verified`。
- 安全边界：当前 `docs/security-bringup.md` 明确 AMFI “No PMGR?” 跳过、VerifiedRoot UFS 未认证、Image4 占位 manifest、rootauth 降级仍存在；正式镜像即使构建成功，也不能记录为“AMFI 通过”“Image4 通过”“根卷已认证”。如构建了诊断镜像（`--config configs/diagnostic.toml` 或 `UNIXNU_DIAGNOSTIC_AMFI=1`），必须单独标注“诊断镜像”，不得与正式镜像结果混记。
- 平台种子 `<seed>` 不在仓库中：记录只写“来源：本地 `unixnu.local.toml` / CI secret `UNIXNU_UNIQUE_CHIP_ID`”和必要的非敏感指纹，不写明文 seed；同时记录发现的历史文档字面量风险（见 0.3）。
- 不要只记最终“通过/失败”：失败时记录失败的步骤、命令、退出码、日志末尾关键行和最后确认阶段；阻断时记录缺失输入/源码项（例如 0.3 的 KonaUfs bindings/PMGR 阻断），与“环境错误”区分。

### 5.2 建议记录模板

```text
测试日期 / 测试人：
目标设备 / 配置：instantnoodlep / SM8250 / ios-16.5-20F66 / instantnoodlep_defconfig
仓库版本：
  UniXNU: <branch> @ <40-hex> （是否 dirty：是/否）
  UniXNU-instantnoodlep: <branch> @ <40-hex>
  UniXNU-sm8250-common: <branch> @ <40-hex 或 local dirty 说明>
  uefi-instantnoodlep: <branch> @ <40-hex>
  unixnu.lock 变更：无 / 有（说明）
本地输入（只记路径与 sha256，不写 seed 明文）：
  IPSW：<path> / <sha256 或版本 16.5 20F66>
  data.dbr：<path> / <bytes> / <sha256> / APFS UUID
  trust cache：<path> / <sha256> / 来源（StaticTrustCache/trst 等）
  DTB：<path> / <sha256>
  uefi checkout：<path> / <commit>
  seed 来源：本地 unixnu.local.toml / CI secret（不写值）
主机测试（WSL / macOS）：
  [ ] 环境自检：命令 / 退出码 / 输出
  [ ] fetch：命令 / 退出码 / unixnu.lock 是否变化
  [ ] defconfig + status：命令 / 退出码 / 组件与补丁数
  [ ] package.sh --check：命令 / 退出码 / 补丁数 / 日志
  [ ] porting-record.py check：命令 / 退出码 / 输出
  [ ] 单测：命令 / 退出码 / 结果
  [ ] build kernel：命令 / 退出码 / kernel.macho 大小与 sha256 / kernel.json 摘要 / 日志
  [ ] build package：命令 / 退出码 / EFI 列表 / 日志
  [ ] build firmware：命令 / 退出码 / FD 路径与大小 / sha256 / 日志
  [ ] build payload：命令 / 退出码 / payload.img 大小与 sha256 / payload.json 关键字段 / 日志
  [ ] bootimg：命令 / 退出码 / boot.img 大小与 sha256 / boot.json 关键字段 / 日志
  [ ] 已知阻断：<如 KonaUfs bindings / PMGR / 缺输入；若未遇到写“未遇到”>
QEMU 运行：
  [ ] 未执行
  [ ] 执行（通用 UEFI package smoke）：QEMU/AAVMF 版本 / 命令 / 场景日志与截图 / 结果
  [ ] 执行（XNU 入口 fixture，可选）：fixture、内核/ADT 哈希 / 日志 / 结果
真机观察：
  [ ] 未执行
  [ ] 执行：设备序列 / 固件版本 / boot.img sha256 / 启动命令 / 日志来源
      阶段 1 UEFI：<观察到/失败/未到>
      阶段 2 UniXNU：<...>
      阶段 3 负载：<...>
      阶段 4 DarwinBoot：<...>
      阶段 5 内核入口：<...>
      阶段 6 存储与根卷：<...>
      阶段 7 用户态：<...>
      分项：启动 / 存储 / 显示 / 输入 / GPU / 网络 / 音频 / 电源
安全与限制：security_bypass 项（AMFI/VerifiedRoot/Image4/rootauth）是否仍存在；诊断镜像是否被混用
未覆盖项 / 阻断项 / 下一步：
```

---

## 6. 本次交付边界

- 本文件只新增手册，不修改设备仓库的 `board.toml`、`scripts/`、`configs/`、`dts/`、`patches/` 或 UniXNU 主仓脚本。
- 编写阶段未运行 WSL 构建、未生成任何镜像、未运行 QEMU、未连接真机；所有命令均需在 WSL/macOS/GitHub runner 上按实际结果填写记录。
- 当前仓库最需要维护者先确认的两项：**目标 OS 到底是 `ios-16.5-20F66` 还是迁移到 `ipados-17.7.11`**；以及**主仓 KonaUfs bindings/PMGR 阻断与 `board.toml` 缺少 `[bootimg] dtb` / `skip_setup_tool` / seed 字面量清理**。在这些确认前，请把对应失败记录为“阻断/未覆盖”，不要记为测试通过。
