# boot-ufs138：正式参数验证镜像（item 18/E3）

> `hardware_tested = true` — 本镜像已上机（boot-ufs138.img md5 `7ab4fade8f282120fc1bddd161eb21b4`）；实机 panic 见下文“实机结果”。

## 目的

验证 E3 把 `cpumask=0xff`、`armcpu-self-ipi=1`、`kona-publish-reverse=1`、`build-tag=in2020`
从正式集移除后，8 核是否仍能起来。镜像已上机（`hardware_tested = true`），构建配方仍在本地执行；实机结果见“实机结果”。

## 构建配方

`scripts/build-ufs138.sh`：

```sh
cd /opt/UniXNU
unset KONA_OFFICIAL_DISPLAY KONA_APPLE_CLCD KONA_PURE XNU_NATIVE_PAN \
  UNIXNU_DIAGNOSTIC_AMFI UNIXNU_UNIQUE_CHIP_ID JOBS
./unixnu build kernel  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y
./unixnu build payload -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y
python3 ./unixnu bootimg -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  -o /opt/in2020/boot/boot-ufs138.img
```

- 构建输入全部来自 `unixnu.local.toml`（device/uefi/fd/dtb/trust_cache/data_ramdisk/unique_chip_id/jobs）。
- 没有 `--config` overlay、没有 `KONA_*`/`XNU_*`/`UNIXNU_DIAGNOSTIC_AMFI`/`UNIXNU_UNIQUE_CHIP_ID` 环境变量。
- 正式 `kernel_args`（`payload.json` 实测）：

```
-v debug=0x14e boot-progress=1 -no_slto_panic kextlog=0xfff native-ufs-root=1
pmgr=2 qcom-usb-debug=1 smp=1 armcpu-spi-ipi=1
```

## 产物与 md5（2026-12-13）

| 产物 | 大小 | md5 |
| --- | --- | --- |
| `kernel/kernel.macho` | 56,635,392 B | `ba5c133c788f51166bdd093da4664928` |
| `payload/payload.img` | 134,217,728 B (128 MiB) | `2df701d46f134dc47dfceb90e5ed357d` |
| `/opt/in2020/boot/boot-ufs138.img` | 139,321,344 B | `7ab4fade8f282120fc1bddd161eb21b4` |
| UEFI FD `SILICIUM_UEFI.fd`（固定输入） | 4,194,304 B | `90043951faa74391714b7d4a69bb3c3f` |

干净树证据：构建前、构建后 `git -C /opt/in2020/ufs52b-dev status --porcelain` 均为空
（`build/`、`root_hash/`、`*.log` 已在 `.gitignore`）。

## 正式参数逐项表（payload.json 实测 10 项，安全开关 0 项）

| # | 参数 | 来源 | 说明 |
| --- | --- | --- | --- |
| 1 | `-v` | 官方 boot-arguments | verbose |
| 2 | `debug=0x14e` | 官方 | debug mask |
| 3 | `boot-progress=1` | 官方 + zzz-boot-progress.patch | 启动进度 |
| 4 | `-no_slto_panic` | 官方 | 抑制 SLTO panic |
| 5 | `kextlog=0xfff` | 官方 | kext 日志 |
| 6 | `native-ufs-root=1` | 官方 | 原生 UFS root |
| 7 | `pmgr=2` | 官方 + payload guard | native root 必需 |
| 8 | `qcom-usb-debug=1` | 组件 QcomXnuUsbDebug | USB CDC-ACM |
| 9 | `smp=1` | 官方 | 8 核 secondary |
| 10 | `armcpu-spi-ipi=1` | 官方 | GICD-pended SPI IPI 路由 |

安全/诊断开关（`amfi_get_out_of_my_way`、`kona-allow-unverified`、
`kona-cs-attach-nocheck`、`cs_debug`、`kona-publish-reverse`、`cpumask`、
`armcpu-self-ipi`、`build-tag`）在正式行中均为 0 项；
`grep -n 'kernel_args' board.toml` 与 `payload.json.kernel_args` 一致。

## 复现命令（formal 与 diag）

```sh
# formal（ufs138）：无 --config、无诊断环境
cd /opt/UniXNU
./unixnu build kernel  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y
./unixnu build payload -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y
python3 ./unixnu bootimg -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  -o /opt/in2020/boot/boot-ufs138.img

# diag：同一个 --out，叠加唯一诊断 overlay 与 AMFI 诊断预链接开关
UNIXNU_DIAGNOSTIC_AMFI=1 ./unixnu build kernel \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml
UNIXNU_DIAGNOSTIC_AMFI=1 ./unixnu build payload \
  -D /opt/in2020/ufs52b-dev --os ios-16.5-20F66 --out /opt/in2020/out-ufs52y \
  --config /opt/in2020/ufs52b-dev/configs/diagnostic.toml
```

## 上机判据（8 核）

1. 串口/USB CDC-ACM 日志中 `armcpu`/`smp` 段出现 cpu0..cpu7 的 secondary 进入检查点，且
   `armcpu-spi-ipi=1` 的 SPI 1008..1015 路由把跨核 IPI 送达（SIGPdisabled 被清）。
2. 在 rootauth panic 之前能看到 8 个核的心跳/入口打印；若只有 cpu0，判 E3 失败。
3. 失败时按 `porting.toml` diagnostics 的删除条件回退：把 `cpumask=0xff`/`armcpu-self-ipi=1`
   以**显式标定的板级参数**放回，不得静默混入正式集；`kona-publish-reverse=1` 若导致 OS/SystemOS
   发布顺序反转，同样按标定流程处理。
4. 该镜像没有 root hash 链，正式启动预计在 `rootvp not authenticated after mounting` panic；
   8 核判据必须在 panic 前读取，不能用 panic 作为失败/成功判据。

## 风险

- 移除 `cpumask=0xff`/`armcpu-self-ipi=1` 可能让 XNU 只识别部分 CPU 或 IPI 延迟；
  `armcpu-spi-ipi=1` 是官方表内路由，但仍需上机确认。
- 移除 `kona-publish-reverse=1` 可能让 SystemOS/OS 发布顺序与 mount 窗口不匹配。
- 移除 `build-tag=in2020` 只影响镜像关联，不影响启动。

## 固件步骤（E6）

- 仓库脚本 `scripts/build-firmware.sh`：默认只验证固定 FD 的 commit/size/sha256；`--build` 才重跑 `./unixnu build firmware -D ... --uefi ... --out ...`。
- 本轮实测：FD 4,194,304 B，sha256 `b5ed8475c4d324e13a8a805d8725285a61eb54c57be567cf8c4f1c081b2c7b4b`，source `6d51b0a2fbb6e17ede87dec5d797b7b720bf6b5e`。
- bootimg 从 `unixnu.local.toml` 的 `fd` 读取，不再用内联 `--fd`。

## 实机结果（ufs138，2026-12-13）

- 镜像：`/opt/in2020/boot/boot-ufs138.img`，139,321,344 B，md5 `7ab4fade8f282120fc1bddd161eb21b4`（固定 FD md5 `90043951…`）。
- 结果：**未启动**。正式 10 项参数下 panic：
  `rootvp not authenticated after mounting`
- 位置/行号：`bsd/vfs/vfs_syscalls.c:1509`；mount 源 `disk5s1 Root Volume`，
  提示 root hash authentication is required。
- 结论：E3 移除的 4 个安全开关（`amfi_get_out_of_my_way=1`、
  `kona-allow-unverified=1`、`kona-cs-attach-nocheck=1`、`cs_debug=1`）在当前未验证根卷上
  是**必需**的；正式集在 VerifiedRoot 落地前必然 panic。ufs138 证明“正式集不含安全开关”
  在记录上成立，但不能作为可启动镜像。
- 读法：8 核判据必须在 rootauth panic（vfs_syscalls.c:1509）**之前**读取；panic 之后不再有
  可用窗口。ufs138 本身没有通过该判据的窗口，ufs139 用同一正式参数
  + 仅这 4 个开关的 overlay（`configs/ufs139-sec.toml`）重新验证。删除条件：VerifiedRoot
  落地后同一正式镜像无需这 4 个开关即可到 launchd。
