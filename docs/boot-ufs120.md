# boot-ufs120：真实 Apple logo 帧（2x 居中，黑底白标）

B 线改用主机渲染的真实 Apple 标志位图。ufs120 把 swap 线程的
TEST FRAME/文字帧替换为黑底 + 居中 2x logo，其余沿用 ufs107 稳定显示配置。
未刷机。

## 1. 位图

- `C:\Users\132\ptools\kona_logo.h`（1bpp、MSB first、行宽 60B、
  W=480 H=590）；
- 已复制为 `scripts/kona_logo.h`，probe `#include "kona_logo.h"`。

## 2. 绘制

- `kona_draw_static_frame()` 先整帧填黑 `0xff000000`；
- 若 `kona-logo`（默认 1）为真：
  - 2x 放大 480x590 → 960x1180；
  - 居中 at x=(1080-960)/2=60、y=(2376-1180)/2=598；
  - 置位像素画 2x2 白色 `0xffffffff`；
  - 首次打印 `kona logo: draw w=960 h=1180 at=60,598`；
- `kona-logo=0` 时退回 `UNIXNU` 文字帧。

## 3. 显示配置（ufs107 基线）

`kona-custom=1`、AppleH1CLCD、`IOFramebuffer=boolean`、官方属性、
deferred swap（`kona-swap-start=20`）、gc、8 核、安全闸、`kona-completion=0`；
payload 关键参数（qcom-usb-debug/serial/-v/debug/native-ufs-root/pmgr）最前，
显示/logo 参数在后。

## 4. 四个 md5

构建走 `/opt/in2020/build-lock.sh`、`JOBS=6`、`UNIXNU_DIAGNOSTIC_AMFI=1`、
`XNU_NATIVE_PAN=1`、`UNIXNU_UNIQUE_CHIP_ID=a6cefefc`。

| 产物 | md5 | sha256 | 大小 |
| --- | --- | --- | ---: |
| **`/opt/in2020/boot/boot-ufs120.img`** | **`693dc767b9c190d3291f9738c6b05df1`** | `ef7920579944c58f53c4aca36c8923142c4483af33faeda0d7bba63a304f4e42` | 139321344 |
| `out-ufs52y/…/kernel/kernel.macho` | `934f3af30d17f73109c4f684e2d7dd63` | `d8c70059be99b1db6eb8dbb452810731244c34638401e4eb8a17b7947e7805b6` | 56184832 |
| `out-ufs52y/…/payload/payload.img` | `21341aec70f17868a16a6f70d1eefc2b` | `631c80890e754b5fd231863f410c4ffa4b0760e79b629752bcd7a4e7797e9a4f` | 134217728 |
| `/opt/in2020/boot/ufs50-trustcache.v2` | `03157339a954724341e2c9efdc60d9fc` | `30ad2b4b7d6c904df0746da0dae3bb903371a482a77d0731f34a3671ac2c8ba6` | 67704 |

payload 内内核 sha256：`1b453a451bf6f2c931d6c06a10d3422f47b7db0cd1866342292c926bc49db0fb`；ADT sha256：
`92369640fe479ee12688c59cdc74f998e4752e8989cd76d5d67e6a8c12b03b07`；payload 内 kernel args：

```
boot-progress=2 qcom-usb-debug=1 serial=3 -v debug=0x14e native-ufs-root=1 pmgr=2 kona-skip-ignition=1 amfi_get_out_of_my_way=1 kona-allow-unverified=1 kona-cs-attach-nocheck=1 cs_debug=1 offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 offline-legacy-pm=1 offline-legacy-phase=4 artwork-display-gamut=sRGB kona-legacy-start=1 kona-legacy-register=1 kona-clcd=H1 kona-custom=1 kona-swap-start=20 kona-logo=1 kona-completion=0 kona-exec-sym=0 smp=1 cpumask=0xff build-tag=ufs120 -no_slto_panic kextlog=0xfff kona-publish-reverse=1 armcpu-self-ipi=1 armcpu-spi-ipi=1
```

## 5. 判据 / 边界

- panic=0、用户态 boot task 出现；
- 屏幕黑底白色 Apple logo（居中、2x）、串口正常；
- 本轮只本地构建，**未刷机**，`hardware_tested=False`。
