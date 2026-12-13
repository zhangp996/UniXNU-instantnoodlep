# boot-ufs147：冻结正式集（unixnu.local.toml + 正式 10 项，无 overlay）

> `hardware_tested = true` — 已在 IN2020 实机验证（2026-12-13，镜像 md5
> `bd0324ee31cc42b782dc7fbaef47e745`）：**panic=0、boot task=63**、
> `kona cpu: cpus=8 avail=8 run=7`（step 全 7）、NativeUfs owner auth
> `verified=1 accepted=1`（136 次；OS `97A3EB1A-…` 与 SystemOS `556915A0-…`
> 两窗口 policy_uuid 一致）、**`bit3=1`**。正式 10 项参数，无 overlay、
> 无安全开关、无 `kona-skip-ignition`。
>
> 这是 ufs146 owner-root 链打通后的**冻结正式集**：只用 `unixnu.local.toml`
> 与本板正式 10 项 `kernel_args`。ufs147 实机通过后已执行冻结收尾：删除
> `configs/ufs139..144-sec.toml` 诊断 overlay，并从构建脚本移除
> `UNIXNU_DIAGNOSTIC_AMFI` 构建开关引用（见 §6）。

## 1. 配方（scripts/build-ufs147.sh）

| 项 | 值 |
| --- | --- |
| 本地输入 | `/opt/in2020/UniXNU/unixnu.local.toml`（device、uefi、dtb、fd、trust_cache、data.dbr、`unique_chip_id = a6cefefc`、jobs=6） |
| 配置 | `./unixnu defconfig instantnoodlep_defconfig -D … --os ios-16.5-20F66 --out …`；`.config` 含 `libVerifiedRootProbe.a` |
| 内核/payload/bootimg | 均**不带** `--config`；`unset KONA_* XNU_* UNIXNU_DIAGNOSTIC_AMFI UNIXNU_UNIQUE_CHIP_ID` |
| 断言 | owner 策略/consumer 符号齐全；`payload.json` 参数**恰为正式 10 项**且无任何安全/ignition 开关；构建结束 `git -C DEV status --porcelain` 为空 |
| 产物 | `/opt/in2020/boot/boot-ufs147.img` |

## 2. 正式 10 项参数（payload.json）

```
-v debug=0x14e boot-progress=1 -no_slto_panic kextlog=0xfff \
native-ufs-root=1 pmgr=2 qcom-usb-debug=1 smp=1 armcpu-spi-ipi=1
```

## 3. 构建期证据

| 检查 | 结果 |
| --- | --- |
| owner 策略 | `VROOT01` 出现 **2** 次（OS / SystemOS） |
| 策略/授权符号 | `_verified_root_policies`、`_verified_root_key`、`_vr_open`、`_native_ufs_device_authorized`、`_native_ufs_print_media_inventory` |
| 状态点 | `_native_owner_cache_authorized`、`_native_owner_cache_root_recheck` |
| 参数 | `payload.json` 为正式 10 项，无 overlay、无安全开关、无 `kona-skip-ignition` |
| 唯一芯片 ID | `0xa6cefefc`（来自 `unixnu.local.toml`） |
| 干净树 | 构建结束 `git -C /opt/in2020/ufs52b-dev status --porcelain` 为空 |

## 4. 产物与四个 md5

| 产物 | 大小 | md5 | sha256 |
| --- | --- | --- | --- |
| `out-ufs52y/…/kernel/kernel.macho` | 121,942,016 B | `ec6458caa6cab246a32d84b24c3d7183` | `14452ff7301a57a8df39a27bff8dcf580ec3a33765432c08e8ae0117fe05d3fb` |
| `out-ufs52y/…/payload/payload.img` | 134,217,728 B | `09147ef339a6ce3f3c1ed885c9c2b87d` | `17759508fae23a6591c594fca26e4f37fb8da19ec896eb063f9a43484f9b8f89` |
| `/opt/in2020/boot/boot-ufs147.img` | 139,321,344 B | `bd0324ee31cc42b782dc7fbaef47e745` | `e96b6e91dd9b829d3a284015a77903aad39461a9cf884a07980ee0c5cd5b9aa0` |
| UEFI FD（固定输入） | 4,194,304 B | `90043951faa74391714b7d4a69bb3c3f` | — |

`payload.json`：`kernel_sha256 = 14452ff7…`。

## 5. 实机结果（ufs147，2026-12-13）

| 判据 | 实机结果 | 结论 |
| --- | --- | --- |
| panic | **0** | 通过 |
| boot task | **63** | 通过 |
| 8 核 | `kona cpu: cpus=8 avail=8 run=7`，step 全 7 | 通过 |
| owner auth | `NativeUfs: owner auth … verified=1 accepted=1`（136 次）；OS `97A3EB1A-…` / SystemOS `556915A0-…` 两窗口 policy_uuid 一致 | 通过 |
| dyld bit3 | **`bit3=1`**（`cache_authorized=1`、`root_recheck=1`；`dyld_flags` 的 bit3 为 1） | 通过 |
| 参数 | 正式 10 项；无 overlay/安全开关/`kona-skip-ignition` | 通过 |
| SpringBoard | 本条未提供 `kona alive` / `kona exit` 行；按 ufs146 规则记录 | 待记录 |

注：ufs146 的 boot task=73 与 ufs147 的 63 **不是回退**。两次是不同镜像、不同采样
窗口的重跑；boot task 是到 `launchd_cache_loader` 的递进序号，受启动时序与采样时刻影响。
两镜像的链路判据（owner `accepted=1`、bit3=1、`cpus=8 avail=8 run=7`、panic=0）一致，
63 仍到达同一里程碑，只是采样窗口内记录到的任务序号不同。

### 复验判据（同一镜像）

1. **owner 链**：`NativeUfs: window[0/1] … policy_uuid=97A3EB1A-… / 556915A0-… verified=1`；
   `NativeUfs: owner auth … binding=media+policy accepted=1`（OS 与 SystemOS 都要）。
2. **cache 授权**：`kona owner: dyld_flags=0x… bit3=1 cache_authorized=1 root_recheck=1 (no ignition)`。
3. **carrier**：`kona carrier: directory match /System/Library/Caches/com.apple.dyld`，
   `rootauth=1 accept=1`。
4. **boot task** 出现并推进（ufs146 已到 73），**panic=0**。
5. **8 核**：`kona cpu: cpus=8 boot=3 avail=8 run=7`、`step=0,7,7,7,7,7,7,7 fail=0`。
6. **SpringBoard/backboardd**：`backboardd(pid=55)` exec；
   用 `kona alive: t=…` 与 `kona exit: comm=SpringBoard …` 行记录 SpringBoard 的
   存活窗口/退出时刻（ufs146 摘录未包含这两类行）。
7. **参数**：串口打印的 kernel args 与正式 10 项一致，无任何安全/ignition 开关；
   `security_bypass` 不再是正式集属性。
8. **ignition**：不出现 `kona ignition: skip sysctl`，也不在
   `security.mac.img4.ignition_blob` 阻塞。

冻结收尾（已在 ufs147 实机通过后执行）：删除 `configs/ufs139..ufs144-sec.toml`
诊断 overlay，并从构建脚本移除 `UNIXNU_DIAGNOSTIC_AMFI` 构建开关引用；
`configs/diagnostic.toml` 仅保留 `boot-progress=2` / `build-tag=diag`，不再携带
四个安全开关。记录同步到 `porting.toml`。

## 6. 说明

- ufs147 只改构建配方与文档，不改内核代码；它与 ufs146 的 owner 链、SystemOS
  绑定逻辑完全一致。
- 冻结收尾删除了 `configs/ufs139..ufs144-sec.toml` 与对应历史脚本中的
  `UNIXNU_DIAGNOSTIC_AMFI` 引用；正式构建路径（`build-ufs147.sh`、`board.toml`、
  `configs/instantnoodlep_defconfig`）不再引用 overlay、安全开关或 ignition 开关。
- 若需复验，按上表判据；失败时按 `docs/boot-ufs146.md` §5 的清单/绑定日志定位，
  不要回退到安全开关，先记录实际 `media_uuid` / `binding` / checkpoint。
