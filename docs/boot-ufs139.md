# boot-ufs139：正式参数 + 仅 4 个 E3 安全开关（8 核验证）

> `hardware_tested = true` — 已上机：8 核判据通过，随后 AMFI/PMGR panic，见“实机结果”。

## 目的

ufs138（正式 10 项、无安全开关）实机 panic 在
`bsd/vfs/vfs_syscalls.c:1509 rootvp not authenticated after mounting`
（disk5s1 Root Volume，root hash authentication required）。ufs139 保持 ufs138 的正式参数，
只加回 E3 移除的 4 个安全开关，用于在 rootauth 之前验证 8 核是否仍能起来。

本镜像已上机（`hardware_tested = true`）；构建配方在本地执行。

## 配方

`scripts/build-ufs139.sh`：

```sh
cd /opt/UniXNU
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_DIAGNOSTIC_AMFI UNIXNU_UNIQUE_CHIP_ID JOBS
./unixnu build kernel  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  --config /opt/in2020/ufs52b-dev/configs/ufs139-sec.toml
./unixnu build payload -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  --config /opt/in2020/ufs52b-dev/configs/ufs139-sec.toml
python3 ./unixnu bootimg -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  --config /opt/in2020/ufs52b-dev/configs/ufs139-sec.toml -o /opt/in2020/boot/boot-ufs139.img
```

`configs/ufs139-sec.toml` 只含 4 个开关，不含 `boot-progress=2`/`build-tag=diag`。

## 参数表（payload.json 实测）

| # | 参数 | 类别 |
| --- | --- | --- |
| 1 | `amfi_get_out_of_my_way=1` | E3 诊断开关 |
| 2 | `kona-allow-unverified=1` | E3 诊断开关 |
| 3 | `kona-cs-attach-nocheck=1` | E3 诊断开关 |
| 4 | `cs_debug=1` | E3 诊断开关 |
| 5 | `-v` | 正式 |
| 6 | `debug=0x14e` | 正式 |
| 7 | `boot-progress=1` | 正式 |
| 8 | `-no_slto_panic` | 正式 |
| 9 | `kextlog=0xfff` | 正式 |
| 10 | `native-ufs-root=1` | 正式 |
| 11 | `pmgr=2` | 正式 |
| 12 | `qcom-usb-debug=1` | 正式（组件） |
| 13 | `smp=1` | 正式 |
| 14 | `armcpu-spi-ipi=1` | 正式 |

## 产物与 md5（2026-12-13）

| 产物 | 大小 | md5 |
| --- | --- | --- |
| `kernel/kernel.macho` | 56,635,392 B | `b15f6484a434ef199bb6649c85d1d35a` |
| `payload/payload.img` | 134,217,728 B (128 MiB) | `a8cf2f794381dcbc719ec31f5d4b1630` |
| `/opt/in2020/boot/boot-ufs139.img` | 139,321,344 B | `061df4ee84c16dcb2a800da392150def` |
| UEFI FD（固定输入） | 4,194,304 B | `90043951faa74391714b7d4a69bb3c3f` |

干净树证据：构建前后 `git -C /opt/in2020/ufs52b-dev status --porcelain` 均为空。

## 上机判据（8 核）

1. 在 `rootvp not authenticated`（vfs_syscalls.c:1509）之前，串口/USB CDC-ACM 日志必须出现
   cpu0..cpu7 的 armcpu/smp secondary 进入检查点。
2. `armcpu-spi-ipi=1` 的 SPI 1008..1015 必须把跨核 IPI 送达（SIGPdisabled 被清）。
3. 只有 cpu0 → E3 移除 `cpumask=0xff`/`armcpu-self-ipi=1` 失败：按 `porting.toml`
   diagnostics 的标定流程显式加回（记录参数、原因、删除条件），**不得默认加回正式集**。
4. 4 个安全开关只用于 bring-up；VerifiedRoot 落地后同一正式镜像无需它们即可到 launchd，
   然后删除 overlay 与本轮次判据。

## 风险

- ufs139 不是生产镜像：4 个安全开关绕过 root/CS 校验，只用于 8 核/根卷验证。
- rootauth panic 仍在（除非 4 个开关把 rootauth 降级并继续）；8 核日志窗口在 panic 前。
- 若 8 核判据仍失败，问题不在安全开关，而在 E3 移除的 cpumask/self-ipi 路径，需按标定处理。

## 实机结果（ufs139，2026-12-13）

- 8 核判据：**通过**。日志多次出现 `kona cpu: cpus=8 avail=8 run=7`，并记录
  `kona bootargs ... smp=1 armcpu-spi-ipi=1`；说明 E3 移除 `cpumask=0xff`/
  `armcpu-self-ipi=1` 后 8 核仍能全部起来。
- 随后 panic：`AMFI: No PMGR?`，位置 `@<fffffff0040619c4>:152`，`boottask=0`。
  原因是 E3 同时移除了 `kona-publish-reverse=1`：ADT 发布顺序改变，AMFI 初始化时 PMGR
  节点尚未发布。
- 结论：`kona-publish-reverse=1` 是当前必需的板级/顺序开关，进诊断 overlay；
  ufs140 在 4 个安全开关之外加回它，其余正式参数不变。删除条件：AMFI 初始化不再依赖
  PMGR 发布顺序（或 PMGR 在 AMFI 之前无条件发布）。
