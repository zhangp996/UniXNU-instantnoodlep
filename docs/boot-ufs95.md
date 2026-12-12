# boot-ufs95：只重导 backboardd 前 8KB（Mach-O 头）

ufs94 两次 dump 合并后缺口 0.41%，但 Mach-O 头两次都丢。ufs95 **只改
payload 参数**，不重建内核逻辑：delay=300、max=8192、off=0，等 SpringBoard
崩溃循环安静后只导前 8KB。未刷机。

## 1. 参数

- `kona-bbdump=1`
- `kona-bbdump-off=0`
- `kona-bbdump-max=8192`（前 8KB：Mach-O header + load commands）
- `kona-bbdump-delay=300`（默认 150，这里 300）
- `kona-bbdump-usbonly=1`（保留）
- `serial=3`、`-v`（保留）

ufs94 的 quiet=1、每行 256B、`off/len/crc` 不变；内核与 ufs94 相同。

## 2. 显示

保持 ufs91 官方对照：`kona-custom=0`、官方 archive、ADT `/vram`、
GOP `0x9C000000`、`offline-legacy-*`、8 核。

## 3. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs95.img`** | **`262cf085c6282366011bb67d89b309ab`** | `b9fb98f6e02753162395abf7a4fa4e92f4232433c0f0570968b345e680721c1c` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `c3902f9af3a8645b0001de52cedfa0a7` | `ece1f407f26b5d704c544ec7cdb14b5c3223c79905adc3a99d143c33593bfa27` | 56127488 |
| `out-ufs52y/…/payload/payload.img` | `d31643982f2360c047f463926e7a5b7d` | `45ca20cc4927595cd95864139fd12f2496de218dc9cf4a8974b8d3c94b9e6ae9` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2`（2820 项） | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`e50a3d131135f528b42f162fcab32f361cbe05ba3b94ced85a2ce3da4ea6c3b9`；ADT sha256：
`a94f25e2741c69a7dd493e3973bb068534009a1ed13fb56d2db137e6a6dfc3ed`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-bbdump=1 kona-bbdump-off=0 kona-bbdump-max=8192 kona-bbdump-delay=300 kona-bbdump-usbonly=1 smp=1 cpumask=0xff kona-completion=0 kona-exec-sym=0 build-tag=ufs95 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 4. 判据 / 边界

- 第三次日志 `off=0x0` 与 `off=0x100` 行 CRC 正确、hex 以 `cffaedfe` 开头；
- 合并后 `backboardd.bin` magic = `cf fa ed fe`；
- 本轮只本地构建，**未刷机**，`hardware_tested=false`。
