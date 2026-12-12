# boot-ufs115：usbonly=0，完全不静音串口

ufs114 串口 0 字节；ufs115 只改串口相关：payload `kona-bbdump-usbonly=0`，
并在代码里**完全移除** `vc_disable_output()`/`gc_enable(FALSE)` 调用。
ls/dump 逻辑不变。未刷机。

## 1. 改动

- board probe：删除 `vc_disable_output()`/`gc_enable(FALSE)`（改为日志
  `console kept`）；
- bbdump 线程：`usbonly=1` 只打印 `vc kept; TEST FRAME skipped`；
  `usbonly=0` 打印 `full console; no vc_disable_output`；两者都不调用
  vc/gc 静音；
- payload：`kona-bbdump-usbonly=0`；
- 保留 `kona-ls=` 三条、`kona-dump-path/off/max`、delay 60、quiet、
  256B/行 + CRC32；
- 显示：ufs111 纯官方 + AppleH1CLCD、custom=0、completion=0。

## 2. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs115.img`** | **`09acdab61facfb36e027e82fc74138d5`** | `e05318e8ce72f96209437c83db8248f5ff26b1037cb8755d2d4af85661709aa2` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `cbc85e16821ee9175496f6a7839ca5b1` | `e0e490a58838719b75bb7e40f031faaf5362cbb1d173c7419c1c27d6cca28790` | 56152064 |
| `out-ufs52y/…/payload/payload.img` | `567c5d72693c34bbf72e71ff4dd1d91e` | `7b2e99584f11ce1cbfe8de031fc3b246a75190439faeb5974f0574a1728fe8ec` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`07f32cfd0007ee8a378f6d502dc3060e8e92ab315722ecbbbb85ec3bf17d3c73`；ADT sha256：
`f34ed4ad654de813b02df57b37c8ccafeb2b8930471d62f5d9a4c8ed2b5663f3`；payload 内 kernel args：

```
boot-progress=2 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 -v serial=3 kona-skip-ignition=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-custom=0 kona-completion=0 kona-exec-sym=0 kona-bbdump=1 kona-bbdump-delay=60 kona-bbdump-usbonly=0 kona-bbdump-quiet=1 smp=1 cpumask=0xff kona-ls=/System/Library/CoreServices/SpringBoard.app kona-ls=/System/Library/CoreServices kona-ls=/System/Library/PrivateFrameworks build-tag=ufs115 debug=0x14e -no_slto_panic kextlog=0xfff native-ufs-root=1 pmgr=2 qcom-usb-debug=1 kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 3. 判据 / 边界

- Windows 出现 `1209:316D`/COM 口；
- 串口出现 `kona ls:` 行；
- 随后按候选文件用 `kona-dump-path` 导出；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
