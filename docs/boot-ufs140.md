# boot-ufs140：正式参数 + 4 安全开关 + kona-publish-reverse（完整启动验证）

## 目的

ufs139 实机 8 核通过（`cpus=8 avail=8 run=7`），但随后 panic
`AMFI: No PMGR?`（`@<fffffff0040619c4>:152`，`boottask=0`）：E3 同时移除了
`kona-publish-reverse=1`，ADT 发布顺序变化使 AMFI 初始化时 PMGR 节点尚未发布。
ufs140 保持 ufs138 的正式 10 项参数，只在诊断 overlay 中加回
`kona-publish-reverse=1`（连同 ufs139 的 4 个安全开关），目标完整启动。

**构建在本地执行；本文件不声称已上机，上机结果需按判据补记。**

## 配方

`scripts/build-ufs140.sh`：

```sh
cd /opt/UniXNU
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_DIAGNOSTIC_AMFI UNIXNU_UNIQUE_CHIP_ID JOBS
./unixnu build kernel  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  --config /opt/in2020/ufs52b-dev/configs/ufs140-sec.toml
./unixnu build payload -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  --config /opt/in2020/ufs52b-dev/configs/ufs140-sec.toml
python3 ./unixnu bootimg -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  --config /opt/in2020/ufs52b-dev/configs/ufs140-sec.toml -o /opt/in2020/boot/boot-ufs140.img
```

`configs/ufs140-sec.toml` 含 4 个安全开关 + `kona-publish-reverse=1`；不含
`cpumask`/`armcpu-self-ipi`/`build-tag`/`boot-progress=2`。

## 参数表（payload.json 实测）

| # | 参数 | 类别 |
| --- | --- | --- |
| 1 | `amfi_get_out_of_my_way=1` | 诊断开关 |
| 2 | `kona-allow-unverified=1` | 诊断开关 |
| 3 | `kona-cs-attach-nocheck=1` | 诊断开关 |
| 4 | `cs_debug=1` | 诊断开关 |
| 5 | `kona-publish-reverse=1` | 当前必需的板级/顺序开关 |
| 6 | `-v` | 正式 |
| 7 | `debug=0x14e` | 正式 |
| 8 | `boot-progress=1` | 正式 |
| 9 | `-no_slto_panic` | 正式 |
| 10 | `kextlog=0xfff` | 正式 |
| 11 | `native-ufs-root=1` | 正式 |
| 12 | `pmgr=2` | 正式 |
| 13 | `qcom-usb-debug=1` | 正式（组件） |
| 14 | `smp=1` | 正式 |
| 15 | `armcpu-spi-ipi=1` | 正式 |

## 产物与 md5（2026-12-13）

| 产物 | 大小 | md5 |
| --- | --- | --- |
| `kernel/kernel.macho` | 56,635,392 B | `8bde1730c4826dc9f2c6a074305a3de8` |
| `payload/payload.img` | 134,217,728 B (128 MiB) | `0529e58f6b555cc4f522dea472f48e7f` |
| `/opt/in2020/boot/boot-ufs140.img` | 139,321,344 B | `d97c124948421d16969ae3d6e5400eb9` |
| UEFI FD（固定输入） | 4,194,304 B | `90043951faa74391714b7d4a69bb3c3f` |

干净树证据：构建前后 `git -C /opt/in2020/ufs52b-dev status --porcelain` 均为空。

## 上机判据（完整启动）

1. 8 核：日志出现 `kona cpu: cpus=8 avail=8 run=7`（多次）与
   `kona bootargs ... smp=1 armcpu-spi-ipi=1`；跨核 IPI 经 SPI 1008..1015 送达。
2. `AMFI: No PMGR?`（`@<fffffff0040619c4>:152`）不再出现；PMGR 在 AMFI 初始化前已发布。
3. boot task 出现（`boottask` 非 0 / boot 阶段推进），panic=0。
4. 用户态正常：launchd/内核日志进入用户态阶段，无 rootauth/AMFI panic。
5. 任一条失败：按日志给出的 AMFI/PMGR 行继续定位，不把诊断开关静默并入正式集。

## 风险与删除条件

- ufs140 仍是 bring-up 镜像：4 个安全开关绕过 root/CS 校验，`kona-publish-reverse=1`
  是当前 AMFI/PMGR 顺序依赖；三者都不得进入正式集。
- 删除条件：VerifiedRoot 落地（formal 无需 4 开关）且 AMFI 初始化不再依赖 PMGR 发布顺序
  （或 PMGR 在 AMFI 前无条件发布）后，删除 `configs/ufs140-sec.toml` 与对应记录。

## 实机结果（ufs140，2026-12-13）

- 8 核：**通过**，`kona cpu: cpus=8 avail=8 run=7`（多次）。
- panic **未消失**：`AMFI: No PMGR?`，位置 `@<fffffff0040619c4>:152`。
- 对比可工作的 ufs136 完整参数：正式集还少了 `kona-skip-ignition=1`（AMFI/PMGR 路径依赖，
  疑为 No PMGR 直接原因）与 `serial=3`（我们的串口设备）。ufs141 在 5 个开关之外加回这两项，
  其余不变；用途与删除条件已登记在 `porting.toml` diagnostics。
