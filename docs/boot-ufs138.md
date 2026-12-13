# boot-ufs138：正式参数验证镜像（item 18/E3）

## 目的

验证 E3 把 `cpumask=0xff`、`armcpu-self-ipi=1`、`kona-publish-reverse=1`、`build-tag=in2020`
从正式集移除后，8 核是否仍能起来。镜像**只本地构建，不刷机**。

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
