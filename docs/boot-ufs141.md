# boot-ufs141：正式 10 项 + 7 诊断开关（补回 kona-skip-ignition 与 serial）

> `hardware_tested = false` — 本地构建完成，未上机；上机判据见下文，结果需按判据补记。

## 目的

ufs140 实机结果：8 核仍通过（`kona cpu: cpus=8 avail=8 run=7`），但
`AMFI: No PMGR?` panic 未消失（`@<fffffff0040619c4>:152`，`boottask=0`）。
对比可工作的 ufs136 完整参数，E3 还多移除了两个正式镜像依赖的项：

- `kona-skip-ignition=1`：`bsd/kern/kern_newsysctl.c` 用 `PE_parse_boot_argn` 解析
  （`zzz-ufs48-ignition-owner.patch`），跳过 owner/AMFI 路径之前的 ignition blob，
  疑为 “No PMGR” 的直接原因；
- `serial=3`：`osfmk/arm/arm_init.c` 的 `PE_parse_boot_argn("serial", ...)` 解析，
  值 3 = `SERIALMODE_OUTPUT|SERIALMODE_INPUT`，即我们的串口控制台设备
  （日志打印 `Serial mode specified: 00000003`）。

ufs141 保持 ufs138 的正式 10 项参数不变，只在诊断 overlay 中把 E3 移除的 5 个开关
（4 个安全开关 + `kona-publish-reverse=1`）连同上述 2 项一起加回，共 7 个 overlay 项、
17 项 payload `kernel_args`。两项的用途与删除条件已登记在 `porting.toml` diagnostics
（commit `d9e4640`）。

## 配方

`scripts/build-ufs141.sh`：

```sh
cd /opt/UniXNU
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_DIAGNOSTIC_AMFI UNIXNU_UNIQUE_CHIP_ID JOBS
./unixnu build kernel  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  --config /opt/in2020/ufs52b-dev/configs/ufs141-sec.toml
./unixnu build payload -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  --config /opt/in2020/ufs52b-dev/configs/ufs141-sec.toml
python3 ./unixnu bootimg -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  --config /opt/in2020/ufs52b-dev/configs/ufs141-sec.toml -o /opt/in2020/boot/boot-ufs141.img
```

`configs/ufs141-sec.toml` 只增加 7 个诊断开关，不含 `cpumask`/`armcpu-self-ipi`/
`build-tag`/`boot-progress=2`；其余构建输入（device/uefi/fd/dtb/trust_cache/
data_ramdisk/unique_chip_id/jobs）全部来自 `/opt/UniXNU/unixnu.local.toml`。

## 参数表（payload.json 实测，17 项）

| # | 参数 | 类别 |
| --- | --- | --- |
| 1 | `amfi_get_out_of_my_way=1` | 诊断安全开关 |
| 2 | `kona-allow-unverified=1` | 诊断安全开关 |
| 3 | `kona-cs-attach-nocheck=1` | 诊断安全开关 |
| 4 | `cs_debug=1` | 诊断安全开关 |
| 5 | `kona-publish-reverse=1` | 当前必需的板级/顺序开关 |
| 6 | `kona-skip-ignition=1` | 当前必需的 AMFI/PMGR 路径开关 |
| 7 | `serial=3` | 串口控制台设备（OUTPUT\|INPUT） |
| 8 | `-v` | 正式 |
| 9 | `debug=0x14e` | 正式 |
| 10 | `boot-progress=1` | 正式 |
| 11 | `-no_slto_panic` | 正式 |
| 12 | `kextlog=0xfff` | 正式 |
| 13 | `native-ufs-root=1` | 正式 |
| 14 | `pmgr=2` | 正式 |
| 15 | `qcom-usb-debug=1` | 正式（组件） |
| 16 | `smp=1` | 正式 |
| 17 | `armcpu-spi-ipi=1` | 正式 |

## 产物与 md5（2026-12-13）

| 产物 | 大小 | md5 |
| --- | --- | --- |
| `kernel/kernel.macho` | 56,635,392 B | `e2f0952215101eb1eee4e66ad1f51d9a` |
| `payload/payload.img` | 134,217,728 B (128 MiB) | `438c4c9a81793ab142e8b0f6c061996e` |
| `/opt/in2020/boot/boot-ufs141.img` | 139,321,344 B | `8f2eb59590f05d0532372c018ac08275` |
| UEFI FD（固定输入） | 4,194,304 B | `90043951faa74391714b7d4a69bb3c3f` |

干净树证据：构建前后 `git -C /opt/in2020/ufs52b-dev status --porcelain` 均为空
（`build/`、`root_hash/`、`*.log` 已在 `.gitignore`）。

## 上机判据

1. panic=0，且 `AMFI: No PMGR?`（`@<fffffff0040619c4>:152`）不再出现；
   `kona-skip-ignition=1` 生效的证据是 owner/ignition 路径的启动日志。
2. boot task 出现（`boottask` 非 0 / boot 阶段推进）。
3. 8 核：日志多次出现 `kona cpu: cpus=8 avail=8 run=7`，并出现
   `kona bootargs ... smp=1 armcpu-spi-ipi=1`；`serial=3` 生效时打印
   `Serial mode specified: 00000003`。
4. 用户态正常：launchd/日志进入用户态阶段，无 rootauth/AMFI panic。
5. 若仍 panic：把 panic 行（含地址与行号）与 ufs136/ufs141 的完整参数对比一起给出，
   不再盲目增加开关。

## 风险与删除条件

- ufs141 仍是 bring-up 镜像：4 个安全开关绕过 root/CS 校验，`kona-publish-reverse=1`
  是当前 AMFI/PMGR 发布顺序依赖，`kona-skip-ignition=1` 跳过 ignition blob，
  `serial=3` 选择串口控制台；7 项都不得进入正式集。
- 删除条件：VerifiedRoot 落地（正式镜像无需 4 个安全开关）且 AMFI 初始化不再依赖
  PMGR 发布顺序与 ignition skip（或 PMGR 在 AMFI 前无条件发布）后，删除
  `configs/ufs141-sec.toml` 与对应记录；`serial=3` 在控制台/取证路径不再需要它
  （例如 USB 控制台成为默认）或官方参数表变化时删除。
